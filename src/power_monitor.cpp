/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * power_monitor.cpp
 * -----------------
 * Lecture de l'INA219 : courant (résistance de mesure de 0,1 ohm des modules
 * courants, 3,2 A au plus) et tension d'alimentation.
 */

#include "power_monitor.h"
#include "settings.h"
#include "task_utils.h"
#include <Wire.h>

static const uint8_t INA219_ADDRESS = 0x40;
static const uint8_t REG_CONFIG = 0x00;
static const uint8_t REG_SHUNT = 0x01; // 10 uV par unité, soit 0,1 mA sous 0,1 ohm
static const uint8_t REG_BUS = 0x02;   // 4 mV par unité, à partir du bit 3
// 32 V, +/-320 mV, moyenne de 16 mesures (lisse les parasites du moteur), continu
static const uint16_t INA219_CONFIG = 0x3E67;

static const unsigned long STALE_DELAY = 500;         // Mesure trop ancienne (ms)
static const unsigned long FAULT_DELAY = 5000;        // Délai avant de signaler un capteur muet (ms)
static const unsigned long LOW_VOLTAGE_DELAY = 10000; // Ignore les creux dus au démarrage du moteur (ms)
static const int LOW_VOLTAGE_HYSTERESIS = 300;        // mV

volatile int PowerMonitor::currentMa = 0;
volatile int PowerMonitor::voltageMv = 0;
volatile bool PowerMonitor::voltageLow = false;
volatile bool PowerMonitor::measured = false;
volatile unsigned long PowerMonitor::lastMeasure = 0;
volatile unsigned long PowerMonitor::enabledSince = 0;

static bool isEnabled() { return Settings::get(Setting::CurrentSensor) != 0; }

bool PowerMonitor::isAvailable() {
    return isEnabled() && measured && millis() - lastMeasure < STALE_DELAY;
}

bool PowerMonitor::isFaulty() {
    return isEnabled() && !isAvailable() && millis() - enabledSince >= FAULT_DELAY;
}

bool PowerMonitor::isVoltageLow() { return isAvailable() && voltageLow; }

static bool readRegister(uint8_t reg, int16_t &value) {
    Wire.beginTransmission(INA219_ADDRESS);
    Wire.write(reg);
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom(INA219_ADDRESS, (uint8_t)2) != 2) return false;
    uint8_t high = Wire.read();
    value = (int16_t)(high << 8 | Wire.read());
    return true;
}

static bool configure() {
    Wire.beginTransmission(INA219_ADDRESS);
    Wire.write(REG_CONFIG);
    Wire.write((uint8_t)(INA219_CONFIG >> 8));
    Wire.write((uint8_t)(INA219_CONFIG & 0xFF));
    return Wire.endTransmission() == 0;
}

bool PowerMonitor::measure() {
    int16_t shunt, bus;
    if (!readRegister(REG_SHUNT, shunt) || !readRegister(REG_BUS, bus)) return false;
    currentMa = abs(shunt) / 10; // Valeur absolue : module câblé à l'envers toléré
    voltageMv = ((uint16_t)bus >> 3) * 4;
    lastMeasure = millis();
    measured = true;
    return true;
}

// --- Tâche FreeRTOS : mesures périodiques ---
void PowerMonitor::sensorTask(void *parameter) {
    esp_task_wdt_add(NULL);
    Wire.begin();
    bool configured = false;
    bool wasEnabled = false;
    unsigned long lastVoltageOk = millis();
    for (;;) {
        esp_task_wdt_reset();
        bool enabled = isEnabled();
        if (enabled && !wasEnabled) {
            enabledSince = lastVoltageOk = millis();
            measured = voltageLow = false;
        }
        wasEnabled = enabled;
        if (!enabled) {
            configured = false;
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        // Reconfiguré après toute erreur : le module a pu perdre son alimentation
        if (!configured) configured = configure();
        if (configured) configured = measure();
        if (!configured) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        int threshold = Settings::get(Setting::LowVoltage);
        if (voltageMv >= threshold + (voltageLow ? LOW_VOLTAGE_HYSTERESIS : 0) || threshold == 0) {
            voltageLow = false;
            lastVoltageOk = millis();
        } else if (millis() - lastVoltageOk >= LOW_VOLTAGE_DELAY) {
            voltageLow = true;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
