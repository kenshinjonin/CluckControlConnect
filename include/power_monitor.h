/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * power_monitor.h
 * ---------------
 * Mesure du courant et de la tension d'alimentation du moteur par un module
 * INA219 (optionnel, réglage « Capteur de courant INA219 »).
 *
 * Le bus I2C peut bloquer : il est lu par une tâche dédiée, la boucle de la
 * porte ne lit que la dernière mesure.
 */

#pragma once

#include <Arduino.h>

class PowerMonitor {
public:
    static void sensorTask(void *parameter);

    static bool isAvailable();       // Capteur activé et mesure récente
    static bool isFaulty();          // Capteur activé mais muet
    static bool isVoltageLow();
    static int getCurrent() { return currentMa; }
    static int getVoltage() { return voltageMv; }

private:
    static bool measure();
    static volatile int currentMa;
    static volatile int voltageMv;
    static volatile bool voltageLow;
    static volatile bool measured;
    static volatile unsigned long lastMeasure;
    static volatile unsigned long enabledSince;
};
