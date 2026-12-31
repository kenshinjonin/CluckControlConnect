// RTC absente : l'heure vient de l'horloge simulée
#pragma once
#include <stdint.h>
struct DateTime {
    DateTime(uint32_t) {}
    uint32_t unixtime() { return 0; }
};
struct RTC_DS3231 {
    bool begin() { return false; }
    bool lostPower() { return true; }
    DateTime now() { return 0; }
    void adjust(DateTime) {}
};
