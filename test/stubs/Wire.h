// Module INA219 simulé à l'adresse 0x40 ; les mesures viennent de test_main.cpp
#pragma once
#include <Arduino.h>
extern bool ina219Present;
int motorCurrentMa();
extern int supplyMv;
struct TwoWire {
    void begin() {}
    void beginTransmission(uint8_t a) { address = a; count = 0; }
    void write(uint8_t b) { if (count++ == 0) reg = b; }
    uint8_t endTransmission() { return ina219Present && address == 0x40 ? 0 : 2; }
    uint8_t requestFrom(uint8_t, uint8_t n) {
        value = reg == 1 ? motorCurrentMa() * 10 : (supplyMv / 4) << 3 | 2;
        next = n;
        return ina219Present ? n : 0;
    }
    int read() { return next-- == 2 ? value >> 8 & 0xFF : value & 0xFF; }
    uint8_t address = 0, reg = 0;
    int count = 0, value = 0, next = 0;
};
inline TwoWire Wire;
