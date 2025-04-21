// CluckControl Connect © 2025 - Auteur : Kenshinjonin
// Licence : MIT

#include "config.h"

Config config = {
    .ssid = "SSID",
    .password = "PASSWORD",
    .latitude = 48.856614000000000,
    .longitude = 2.352221900000000,
    .UTC_OFFSET = 1,
    .buttonPinNumber = 2,
    .motorEnablePinNumber = 4,
    .motorInput1PinNumber = 5,
    .motorInput2PinNumber = 6,
    .upperLimitSwitchPinNumber = 7,
    .lowerLimitSwitchPinNumber = 8,
    .buttonDebounceDelay = 500,
    .maxDoorMovementDuration = 22000,
    .DST_START_MONTH = 3,
    .DST_END_MONTH = 10,
    .DST_CHANGE_DAY = 25
};
// ...existing code...
