/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * settings.h
 * ----------
 * Réglages modifiables à chaud (interface web, MQTT/Home Assistant), conservés
 * en NVS. Une ligne de la table SETTINGS (settings.cpp) suffit à créer le
 * réglage, son champ dans la page web, ses topics et son entité Home Assistant.
 */

#pragma once

#include <Arduino.h>

// Même ordre que la table SETTINGS
enum class Setting : uint8_t {
    AutoMode,
    MinOpening,
    SunriseOffset,
    SunsetOffset,
    DoorType,
    MaxTravel,
    LimitSwitches,
    CurrentSensor,
    ObstacleCurrent,
    LowVoltage,
    AlertLed,
    AlertBuzzer,
    Count
};

// Valeurs de Setting::DoorType, dans l'ordre de ses options
enum DoorType { DOOR_RACK, DOOR_ROPE, DOOR_ACTUATOR };

enum class SettingKind : uint8_t { Switch, Number, Time, Select };

struct SettingInfo {
    const char *id;     // Suffixe du topic MQTT et de l'identifiant Home Assistant
    const char *nvsKey; // 15 caractères au plus
    const char *name;
    SettingKind kind;
    int defaultValue, min, max, step;
    const char *unit;
    const char *options; // Select : libellés séparés par des virgules
    const char *icon;
    bool hardware;       // Refusé pendant un mouvement de la porte
};

class Settings {
public:
    static const int COUNT = (int)Setting::Count;

    static void init();
    static int get(Setting setting) { return values[(int)setting]; }
    static int get(int index) { return values[index]; }
    static const SettingInfo &info(int index);

    // Valeur sous forme de texte : ON/OFF, nombre, HH:MM ou libellé de l'option
    static void format(int index, char *buffer, size_t size);

    // Applique une valeur reçue sous forme de texte ; un nombre hors bornes est
    // ramené à la borne. Retourne nullptr, ou le motif du refus.
    static const char *apply(const char *id, const char *text);

private:
    static void set(int index, int value);
    static volatile int values[COUNT];
};
