/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * settings.cpp
 * ------------
 * Table des réglages modifiables à chaud, lecture/écriture en NVS et
 * conversion depuis/vers le texte échangé avec MQTT et l'interface web.
 */

#include "settings.h"
#include "door_controller.h"
#include "time_manager.h"
#include <Preferences.h>

static Preferences settingsStore;

static const SettingInfo SETTINGS[] = {
    // id, clé NVS, nom, type, défaut, min, max, pas, unité, options, icône, matériel
    {"auto_mode", "autoMode", "Mode automatique", SettingKind::Switch, 1, 0, 1, 1, "", "", "mdi:home-automation", false},
    {"min_opening", "minOpen", "Pas d'ouverture avant", SettingKind::Time, 0, 0, 11 * 60 + 59, 1, "", "", "mdi:clock-start", false},
    {"sunrise_offset", "sunriseOff", "Decalage ouverture", SettingKind::Number, 0, -120, 120, 5, "min", "", "mdi:timer-outline", false},
    // Les poules rentrent à la tombée du jour, pas au coucher astronomique
    {"sunset_offset", "sunsetOff", "Decalage fermeture", SettingKind::Number, 20, -120, 120, 5, "min", "", "mdi:timer-outline", false},
    {"door_type", "doorType", "Type de porte", SettingKind::Select, DOOR_RACK, 0, 2, 1, "", "Moteur et cremaillere,Moteur et corde,Verin electrique", "mdi:door-sliding", true},
    // Un peu plus que la course réelle : au-delà, le moteur est coupé
    {"max_travel", "maxTravel", "Duree max de course", SettingKind::Number, 22, 5, 120, 1, "s", "", "mdi:timer-alert-outline", true},
    {"limit_switches", "limitSw", "Fins de course", SettingKind::Switch, 1, 0, 1, 1, "", "", "mdi:electric-switch", true},
    {"current_sensor", "curSensor", "Capteur de courant INA219", SettingKind::Switch, 0, 0, 1, 1, "", "", "mdi:current-dc", true},
    // Pas de valeur universelle : à régler d'après le courant max observé
    {"obstacle_current", "obstacleMa", "Seuil obstacle (0 = inactif)", SettingKind::Number, 0, 0, 3000, 50, "mA", "", "mdi:car-brake-alert", false},
    {"low_voltage", "lowVoltage", "Seuil tension basse (0 = inactif)", SettingKind::Number, 11000, 0, 26000, 100, "mV", "", "mdi:battery-alert", false},
    {"alert_led", "alertLed", "Voyant d'alerte", SettingKind::Switch, 0, 0, 1, 1, "", "", "mdi:led-on", false},
    {"alert_buzzer", "alertBuzzer", "Buzzer d'alerte", SettingKind::Switch, 0, 0, 1, 1, "", "", "mdi:volume-high", false},
};
static_assert(sizeof(SETTINGS) / sizeof(*SETTINGS) == Settings::COUNT, "un reglage par valeur de Setting");

volatile int Settings::values[Settings::COUNT];

const SettingInfo &Settings::info(int index) { return SETTINGS[index]; }

void Settings::init() {
    settingsStore.begin("coop", false);
    for (int i = 0; i < COUNT; i++) {
        const SettingInfo &s = SETTINGS[i];
        values[i] = constrain(settingsStore.getInt(s.nvsKey, s.defaultValue), s.min, s.max);
    }
}

// Écriture en NVS seulement si la valeur change : une automatisation qui la
// réémettrait en boucle userait inutilement la flash.
void Settings::set(int index, int value) {
    const SettingInfo &s = SETTINGS[index];
    value = constrain(value, s.min, s.max);
    if (value == values[index]) return;
    values[index] = value;
    settingsStore.putInt(s.nvsKey, value);
    Serial.printf("Reglage %s : %d\n", s.id, value);
}

void Settings::format(int index, char *buffer, size_t size) {
    const SettingInfo &s = SETTINGS[index];
    int value = values[index];
    switch (s.kind) {
        case SettingKind::Switch: snprintf(buffer, size, "%s", value ? "ON" : "OFF"); break;
        case SettingKind::Number: snprintf(buffer, size, "%d", value); break;
        case SettingKind::Time:   TimeManager::formatTime(value, buffer, size); break;
        case SettingKind::Select: {
            const char *option = s.options;
            while (value-- > 0) option = strchr(option, ',') + 1;
            snprintf(buffer, size, "%.*s", (int)strcspn(option, ","), option);
            break;
        }
    }
}

// Retourne false si le texte ne correspond pas au type du réglage
static bool parse(const SettingInfo &s, const char *text, int &value) {
    switch (s.kind) {
        case SettingKind::Switch:
            value = strcmp(text, "ON") == 0;
            return value || strcmp(text, "OFF") == 0;
        case SettingKind::Number: {
            char *end;
            value = strtol(text, &end, 10);
            return end != text && (*end == '\0' || *end == '.');
        }
        case SettingKind::Time: {
            int hours, minutes;
            char extra;
            if (sscanf(text, "%2d:%2d%c", &hours, &minutes, &extra) != 2 || hours < 0 || minutes < 0 || minutes > 59) return false;
            value = hours * 60 + minutes;
            return true;
        }
        case SettingKind::Select: {
            size_t length = strlen(text);
            value = 0;
            for (const char *option = s.options; option != nullptr; value++) {
                if (strcspn(option, ",") == length && strncmp(option, text, length) == 0) return true;
                option = strchr(option, ',');
                if (option != nullptr) option++;
            }
            return false;
        }
    }
    return false;
}

const char *Settings::apply(const char *id, const char *text) {
    for (int i = 0; i < COUNT; i++) {
        if (strcmp(SETTINGS[i].id, id) != 0) continue;
        int value;
        if (!parse(SETTINGS[i], text, value)) return "valeur invalide";
        if (SETTINGS[i].hardware && DoorController::getIsDoorMoving()) return "porte en mouvement";
        set(i, value);
        return nullptr;
    }
    return "reglage inconnu";
}
