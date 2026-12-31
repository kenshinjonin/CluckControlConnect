/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * door_controller.cpp
 * -------------------
 * Gère le contrôle de la porte automatique du poulailler :
 *   - Initialisation du matériel (broches, moteur, fins de course)
 *   - File de commandes : le moteur n'est piloté que par doorControlTask
 *   - Sécurités : fins de course, durée max de mouvement, panne de fin de course
 *   - Asservissement jour/nuit selon le lever/coucher du soleil
 */

#include "door_controller.h"
#include "config.h"
#include "task_utils.h"
#include "daytime.h"
#include <Arduino.h>
#include "time_manager.h"
#include "settings.h"
#include "power_monitor.h"
#include <Preferences.h>

// File de commandes : seule interface d'écriture depuis les autres tâches
static QueueHandle_t commandQueue = nullptr;

static Preferences doorPreferences;
static const char *NVS_KEY_POSITION = "lastPos";
enum { POSITION_UNKNOWN, POSITION_TOP, POSITION_BOTTOM };

static const unsigned long SCHEDULE_PERIOD = 30000;        // Asservissement jour/nuit (ms)
static const unsigned long TIME_UNKNOWN_DELAY = 300000;    // Délai laissé à NTP avant alerte (ms)

const char *volatile DoorController::lastEvent = "-";

volatile bool DoorController::isDoorMoving = false;
volatile bool DoorController::previousDoorDirectionUp = true;
volatile bool DoorController::limitSwitchFault = false;
volatile bool DoorController::timeUnknown = false;
volatile bool DoorController::lastFailureObstacle = false;
volatile int DoorController::peakCurrent = 0;
volatile int DoorController::savedPosition = POSITION_UNKNOWN;
volatile uint8_t DoorController::movementFailureCount = 0;
volatile uint8_t DoorController::autoMoveCount = 0;

bool DoorController::manualOverride = false;
unsigned long DoorController::manualOverrideSince = 0;
bool DoorController::automaticMove = false;
bool DoorController::motorRan = false;
int DoorController::idleReadCount = 0;
int DoorController::overloadReadCount = 0;
bool DoorController::releasing = false;
unsigned long DoorController::lastButtonPressTimestamp = 0;
unsigned long DoorController::doorMovementStartTimestamp = 0;
unsigned long DoorController::lastMotorStopTimestamp = 0;
unsigned long DoorController::automationPausedSince = 0;
bool DoorController::automationPaused = false;
int DoorController::limitFaultReadCount = 0;
bool DoorController::lastDaytime = false;
bool DoorController::daytimeInitialized = false;

// --- Accesseurs ---
bool DoorController::getIsDoorMoving() { return isDoorMoving; }
int DoorController::getPeakCurrent() { return peakCurrent; }
const char *DoorController::getLastEvent() { return lastEvent; }

// Alerte déduite de l'état courant, la plus grave d'abord : elle ne peut ni
// rester affichée après la panne, ni être masquée par une autre.
const char *DoorController::getLastAlert() {
    if (limitSwitchFault) return "LIMIT_SWITCH_FAULT";
    if (movementFailureCount >= config.maxMovementFailures) return "DOOR_JAMMED";
    if (movementFailureCount > 0) return lastFailureObstacle ? "OBSTACLE_DETECTED" : "MOVEMENT_TIMEOUT";
    if (autoMoveCount >= config.maxAutoMoves) return "DOOR_DRIFTING";
    if (PowerMonitor::isFaulty()) return "CURRENT_SENSOR_FAULT";
    if (PowerMonitor::isVoltageLow()) return "LOW_VOLTAGE";
    if (timeUnknown) return "TIME_UNKNOWN";
    return "-";
}

// Seul un vérin peut s'en passer : il coupe lui-même son moteur en bout de
// course, ce que la mesure de courant permet de voir. Sans capteur activé, on
// attend donc des fins de course : la porte se signale bloquée, jamais fermée à tort.
bool DoorController::hasLimitSwitches() {
    return Settings::get(Setting::LimitSwitches) || Settings::get(Setting::DoorType) != DOOR_ACTUATOR ||
           !Settings::get(Setting::CurrentSensor);
}

bool DoorController::isAt(bool top) {
    if (!hasLimitSwitches()) return savedPosition == (top ? POSITION_TOP : POSITION_BOTTOM);
    return digitalRead(top ? config.upperLimitSwitchPinNumber : config.lowerLimitSwitchPinNumber) == LOW;
}

void DoorController::savePosition(int position) {
    if (position == savedPosition) return;
    savedPosition = position;
    doorPreferences.putInt(NVS_KEY_POSITION, position);
}

// Appelable depuis n'importe quelle tâche
const char *DoorController::getDoorPosition() {
    if (isDoorMoving) {
        return previousDoorDirectionUp ? "OPENING" : "CLOSING";
    }
    if (isAt(true)) return "OPEN";
    if (isAt(false)) return "CLOSED";
    return "UNKNOWN";
}

// --- Initialisation du contrôleur de porte ---
void DoorController::init() {
    pinMode(config.buttonPinNumber, INPUT_PULLUP);
    pinMode(config.upperLimitSwitchPinNumber, INPUT_PULLUP);
    pinMode(config.lowerLimitSwitchPinNumber, INPUT_PULLUP);

    // Sorties moteur mises à l'état bas avant d'être configurées en sortie :
    // évite toute impulsion parasite sur le pont en H pendant l'initialisation.
    digitalWrite(config.motorEnablePinNumber, LOW);
    digitalWrite(config.motorInput1PinNumber, LOW);
    digitalWrite(config.motorInput2PinNumber, LOW);
    pinMode(config.motorEnablePinNumber, OUTPUT);
    pinMode(config.motorInput1PinNumber, OUTPUT);
    pinMode(config.motorInput2PinNumber, OUTPUT);

    doorPreferences.begin("coop", false);
    savedPosition = doorPreferences.getInt(NVS_KEY_POSITION, POSITION_UNKNOWN);

    pinMode(config.alertLedPinNumber, OUTPUT);
    pinMode(config.alertBuzzerPinNumber, OUTPUT);

    commandQueue = xQueueCreate(8, sizeof(DoorCommand));

    stop();
}

// --- Dépôt d'une commande dans la file ---
bool DoorController::requestCommand(DoorCommand cmd) {
    if (commandQueue == nullptr) return false;
    if (xQueueSend(commandQueue, &cmd, 0) != pdTRUE) {
        Serial.println("File de commandes pleine, commande ignoree");
        return false;
    }
    return true;
}

// --- Temps mort avant réalimentation du moteur ---
// Inverser le sens sans phase de roue libre soumet le pont en H au courant de
// démarrage additionné de la force contre-électromotrice du moteur encore
// lancé : c'est le mode de destruction classique d'un L298N.
void DoorController::applyDeadTime() {
    unsigned long elapsed = millis() - lastMotorStopTimestamp;
    if (elapsed < config.motorReverseDeadTime) {
        vTaskDelay(pdMS_TO_TICKS(config.motorReverseDeadTime - elapsed));
    }
}

// --- Mise en route du moteur, sauf si la porte est déjà en place ---
void DoorController::startMotor(bool up) {
    if (limitSwitchFault) return;
    if (isDoorMoving) {
        if (previousDoorDirectionUp == up) return; // Déjà dans ce sens
        stop(); // Inversion demandée : le temps mort s'applique ci-dessous
    }
    // Déjà en place : démarrer ferait forcer le moteur contre la butée
    if (isAt(up)) return;
    // Vérin sans fin de course externe : l'arrivée serait invisible
    if (!hasLimitSwitches() && !PowerMonitor::isAvailable()) return;
    savePosition(POSITION_UNKNOWN);
    applyDeadTime();
    digitalWrite(config.motorInput1PinNumber, up ? HIGH : LOW);
    digitalWrite(config.motorInput2PinNumber, up ? LOW : HIGH);
    digitalWrite(config.motorEnablePinNumber, HIGH); // Alimentation en dernier
    isDoorMoving = true;
    previousDoorDirectionUp = up;
    doorMovementStartTimestamp = millis();
    peakCurrent = 0;
    motorRan = false;
    idleReadCount = overloadReadCount = 0;
    lastEvent = up ? "OPEN" : "CLOSE";
}

void DoorController::open() { startMotor(true); }
void DoorController::close() { startMotor(false); }

// --- Arrêt du moteur de la porte ---
void DoorController::stop() {
    digitalWrite(config.motorEnablePinNumber, LOW); // Coupure de l'alimentation en premier
    digitalWrite(config.motorInput1PinNumber, LOW);
    digitalWrite(config.motorInput2PinNumber, LOW);
    lastMotorStopTimestamp = millis();
    isDoorMoving = false;
    releasing = false;
    lastEvent = "STOP";
}

// --- Gestion du bouton poussoir ---
void DoorController::handleButtonPress() {
    static int prevButtonState = -1; // -1 : un bouton déjà enfoncé au démarrage est ignoré
    int buttonState = digitalRead(config.buttonPinNumber);

    // Déclenchement sur front descendant franc uniquement. Un bouton maintenu,
    // un contact collé ou un fil pincé (humidité dans le boîtier) doit rester
    // sans effet : sur un simple test de niveau, il relancerait une commande à
    // chaque période d'anti-rebond et ferait cycler le moteur indéfiniment.
    bool fallingEdge = (buttonState == LOW && prevButtonState == HIGH);
    prevButtonState = buttonState;

    if (!fallingEdge) return;
    if (millis() - lastButtonPressTimestamp < config.buttonDebounceDelay) return;
    lastButtonPressTimestamp = millis();

    Serial.println("Appui sur le bouton detecte");

    DoorCommand cmd;
    if (isDoorMoving) {
        cmd = DoorCommand::Stop; // Porte en mouvement : arrêt d'urgence
    } else if (isAt(true)) {
        cmd = DoorCommand::Close;
    } else if (isAt(false)) {
        cmd = DoorCommand::Open;
    } else {
        // Porte arrêtée à mi-course : repartir dans le sens inverse du dernier mouvement
        cmd = previousDoorDirectionUp ? DoorCommand::Close : DoorCommand::Open;
    }
    handleManualCommand(cmd);
}

// --- Commande manuelle (bouton, web, MQTT) ---
// Elle ne suspend l'automatisme que si elle le contredit : un « fermer » de nuit
// qui rencontre un obstacle bénéficie ainsi des nouvelles tentatives.
void DoorController::handleManualCommand(DoorCommand cmd) {
    DoorCommand expected = lastDaytime ? DoorCommand::Open : DoorCommand::Close;
    manualOverride = !daytimeInitialized || cmd != expected;
    manualOverrideSince = millis();
    automationPaused = false;
    movementFailureCount = 0;
    autoMoveCount = 0;
    automaticMove = false;

    switch (cmd) {
        case DoorCommand::Open:  open();  break;
        case DoorCommand::Close: close(); break;
        case DoorCommand::Stop:  stop();  break;
    }
}

// --- Sécurité : coupe le moteur en fin de course, sur obstacle ou au-delà de la durée max ---
void DoorController::checkDoorMovementSafety() {
    if (!isDoorMoving) return;

    unsigned long elapsed = millis() - doorMovementStartTimestamp;
    bool rope = Settings::get(Setting::DoorType) == DOOR_ROPE;
    bool arrived;

    // Le pic de courant au démarrage ne dit rien de l'effort
    bool currentKnown = elapsed >= config.motorInrushDelay && PowerMonitor::isAvailable();
    int current = currentKnown ? PowerMonitor::getCurrent() : 0;
    if (current > peakCurrent) peakCurrent = current;

    if (hasLimitSwitches()) {
        // Arrêt immédiat, sans confirmation sur plusieurs lectures : un arrêt
        // intempestif est rattrapé au cycle suivant de l'asservissement, alors
        // qu'un arrêt retardé laisse le moteur forcer contre la butée.
        arrived = isAt(previousDoorDirectionUp);
    } else {
        // Vérin : le courant retombe quand il coupe son moteur en bout de course.
        // Un courant nul depuis le départ peut être un fil coupé : ce n'est pas
        // une arrivée, le mouvement finira en échec.
        if (current >= config.motorIdleCurrent) motorRan = true;
        idleReadCount = currentKnown && current < config.motorIdleCurrent ? idleReadCount + 1 : 0;
        arrived = motorRan && idleReadCount >= 3;
    }

    if (arrived) {
        bool released = releasing;
        bool up = previousDoorDirectionUp;
        stop();
        if (!hasLimitSwitches()) savePosition(up ? POSITION_TOP : POSITION_BOTTOM);
        if (released) return; // Obstacle dégagé, mais la fermeture reste à refaire
        movementFailureCount = 0;
        automationPaused = false;
        if (automaticMove && autoMoveCount < config.maxAutoMoves) autoMoveCount++;
        return;
    }

    // Surintensité : le moteur force. Sans objet quand une corde descend la
    // porte : un obstacle la détend, le courant baisse au lieu de monter.
    int threshold = Settings::get(Setting::ObstacleCurrent);
    bool overload = threshold > 0 && current >= threshold && (previousDoorDirectionUp || !rope);
    overloadReadCount = overload ? overloadReadCount + 1 : 0;
    if (overloadReadCount >= 3) {
        movementFailed(true);
        return;
    }

    unsigned long limit = Settings::get(Setting::MaxTravel) * 1000UL;
    // Corde déroulée sur un obstacle : il faut d'abord la rembobiner, et la
    // montée est plus lente que la descente
    if (releasing && rope) limit += limit / 2;
    if (elapsed >= limit) movementFailed(false);
}

void DoorController::movementFailed(bool obstacle) {
    Serial.println(obstacle ? "Obstacle detecte, arret du moteur" : "Duree max de mouvement depassee, arret du moteur");
    bool up = previousDoorDirectionUp;
    stop();
    lastFailureObstacle = obstacle;
    movementFailureCount++;
    // Nouvelle tentative différée, décidée par runSchedule()
    automationPaused = true;
    automationPausedSince = millis();

    // Fermeture bloquée : rouvrir libère une poule coincée. Le dernier essai
    // laisse la porte en bas, au cas où seule la fin de course serait en panne.
    if (!up && movementFailureCount < config.maxMovementFailures) {
        open();
        releasing = isDoorMoving;
    }
}

// --- Voyant clignotant et bip toutes les 30 s tant qu'une alerte est présente ---
void DoorController::updateIndicators() {
    bool alert = strcmp(getLastAlert(), "-") != 0;
    digitalWrite(config.alertLedPinNumber, alert && Settings::get(Setting::AlertLed) && millis() % 1000 < 500);
    digitalWrite(config.alertBuzzerPinNumber, alert && Settings::get(Setting::AlertBuzzer) && millis() % 30000 < 200);
}

// --- Détection de panne : les deux fins de course actives simultanément ---
// Physiquement impossible sur une porte : câble en court-circuit ou interrupteur HS.
// Trois lectures consécutives en défaut (150 ms) sont exigées pour écarter un
// parasite ; tant que la panne est présente, tout mouvement est refusé.
void DoorController::checkLimitSwitchFault() {
    bool upperLimitActive = digitalRead(config.upperLimitSwitchPinNumber) == LOW;
    bool lowerLimitActive = digitalRead(config.lowerLimitSwitchPinNumber) == LOW;

    if (hasLimitSwitches() && upperLimitActive && lowerLimitActive) {
        if (limitFaultReadCount < 3) limitFaultReadCount++;
        if (limitFaultReadCount >= 3 && !limitSwitchFault) {
            limitSwitchFault = true;
            if (isDoorMoving) {
                stop();
            }
            Serial.println("Panne fins de course : haut et bas actifs simultanement");
        }
    } else {
        limitFaultReadCount = 0;
        if (limitSwitchFault) {
            limitSwitchFault = false;
            Serial.println("Panne fins de course disparue, mouvements reautorises");
        }
    }
}

// --- Asservissement jour/nuit de la porte ---
// Logique basée sur l'état plutôt que sur l'instant exact du lever/coucher :
// un événement manqué (reboot, tâche retardée) est rattrapé au cycle suivant.
void DoorController::runSchedule() {
    int sunriseTime = TimeManager::getSunriseMinutes();
    int sunsetTime = TimeManager::getSunsetMinutes();
    int currentTime = TimeManager::getCurrentTimeMinutes();

    // Horaires indisponibles (RTC absente, date ou éphémérides invalides) :
    // l'automatisme reste gelé plutôt que d'agir sur une heure fantaisiste.
    if (sunriseTime < 0 || sunsetTime < 0 || currentTime < 0) {
        if (millis() >= TIME_UNKNOWN_DELAY) timeUnknown = true;
        return;
    }
    timeUnknown = false;

    bool daytime = isDaytime(sunriseTime, sunsetTime, currentTime);
    if (!daytimeInitialized || daytime != lastDaytime) {
        // Transition jour/nuit : l'automatisme reprend la main
        if (daytimeInitialized) {
            manualOverride = false;
            automationPaused = false;
            movementFailureCount = 0;
            autoMoveCount = 0;
        }
        lastDaytime = daytime;
        daytimeInitialized = true;
    }

    if (isDoorMoving || limitSwitchFault) return;

    // Porte en place, y compris remise à la main : plus de blocage à signaler
    if (isAt(daytime)) {
        // (sauf fermeture manuelle ratée : rouverte, la porte est « en place » de jour)
        if (!manualOverride) {
            movementFailureCount = 0;
            automationPaused = false;
        }
        return;
    }

    if (!Settings::get(Setting::AutoMode)) {
        manualOverride = false; // Repartir d'un état neuf à la réactivation
        return;
    }

    // Une priorité manuelle expire la nuit : un « ouvrir » ou un « stop » oublié
    // laisserait sinon la porte ouverte aux prédateurs jusqu'au matin.
    if (manualOverride && !daytime && millis() - manualOverrideSince >= config.nightRetryDelay) {
        manualOverride = false;
    }
    if (manualOverride) return;

    // Moteur relancé sans fin par une porte qui ne tient pas sa position
    if (autoMoveCount >= config.maxAutoMoves) return;

    // Blocage avéré : quelques essais espacés la nuit, aucun le jour. Le nombre
    // est borné pour ne pas griller le moteur si une fin de course est en panne.
    bool jammed = movementFailureCount >= config.maxMovementFailures;
    if (jammed && (daytime || movementFailureCount >= 2 * config.maxMovementFailures)) return;

    unsigned long retryDelay = jammed ? config.nightRetryDelay : config.automationRetryDelay;
    if (automationPaused && millis() - automationPausedSince < retryDelay) return;
    automationPaused = false;

    automaticMove = true;
    daytime ? open() : close();
}

// --- Tâche FreeRTOS : pilotage moteur, bouton, sécurités et asservissement ---
// Seule tâche autorisée à écrire sur les sorties du pont en H.
void DoorController::doorControlTask(void *parameter) {
    esp_task_wdt_add(NULL);
    unsigned long lastSchedule = millis() - SCHEDULE_PERIOD;
    for (;;) {
        esp_task_wdt_reset();

        checkLimitSwitchFault();
        handleButtonPress();

        DoorCommand cmd;
        while (commandQueue != nullptr && xQueueReceive(commandQueue, &cmd, 0) == pdTRUE) {
            handleManualCommand(cmd);
        }

        if (millis() - lastSchedule >= SCHEDULE_PERIOD) {
            lastSchedule = millis();
            runSchedule();
        }

        checkDoorMovementSafety();
        updateIndicators();

        vTaskDelay(pdMS_TO_TICKS(50)); // Vérification toutes les 50 ms
    }
}
