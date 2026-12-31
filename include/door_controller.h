/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * door_controller.h
 * -----------------
 * Déclaration de la classe DoorController.
 *
 * Modèle de concurrence : le moteur n'est piloté que par doorControlTask
 * (écrivain unique), qui porte aussi l'asservissement jour/nuit et le bouton.
 * MQTT et l'interface web passent par requestCommand(), qui dépose la demande
 * dans une file FreeRTOS. Cette tâche ne fait aucun appel réseau : les états
 * sont lus par mqttTask via les accesseurs, un envoi bloqué ne peut donc pas
 * retarder l'arrêt du moteur.
 */

#pragma once

#include <Arduino.h>

// Commandes acceptées par la file
enum class DoorCommand : uint8_t {
    Open,
    Close,
    Stop
};

class DoorController {
public:
    static void init();

    // Dépose une commande manuelle dans la file. Retourne false si la file est pleine.
    static bool requestCommand(DoorCommand cmd);

    // Mode automatique, conservé en NVS. Désactivé, seules les commandes
    // manuelles pilotent la porte ; les sécurités du moteur restent actives.
    static bool isAutoMode();
    static void setAutoMode(bool enabled);

    static void doorControlTask(void *parameter);

    static bool getIsDoorMoving();
    static const char *getLastEvent();
    static const char *getLastAlert();
    static const char *getDoorPosition();

private:
    // Pilotage moteur : strictement réservé à doorControlTask
    static void open();
    static void close();
    static void stop();
    static void applyDeadTime();

    static void handleButtonPress();
    static void handleManualCommand(DoorCommand cmd);
    static void checkDoorMovementSafety();
    static void checkLimitSwitchFault();
    static void runSchedule();

    // Uniquement des littéraux : l'écriture se réduit à celle d'un pointeur, ce
    // qui reste sûr quand une autre tâche les lit (une String ne le serait pas).
    static const char *volatile lastEvent;

    static volatile bool isDoorMoving;
    static volatile bool previousDoorDirectionUp;
    static volatile bool limitSwitchFault;
    static volatile bool timeUnknown;
    static volatile bool autoMode;
    static volatile uint8_t movementFailureCount;
    static volatile uint8_t autoMoveCount;

    // État propre à doorControlTask
    static bool manualOverride;
    static unsigned long manualOverrideSince;
    static bool automaticMove;
    static bool releasing; // Réouverture après une fermeture bloquée
    static unsigned long lastButtonPressTimestamp;
    static unsigned long doorMovementStartTimestamp;
    static unsigned long lastMotorStopTimestamp;
    static unsigned long automationPausedSince;
    static bool automationPaused;
    static int limitFaultReadCount;
    static bool lastDaytime;
    static bool daytimeInitialized;
};
