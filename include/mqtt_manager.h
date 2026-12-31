/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * mqtt_manager.h
 * --------------
 * Déclaration de la classe MQTTManager pour la gestion MQTT :
 *   - Initialisation et gestion de la connexion MQTT
 *   - Publication et souscription des topics
 *   - Publication Home Assistant Discovery
 *   - Tâche FreeRTOS pour la gestion asynchrone
 */

#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include <WiFi.h>
#include <PubSubClient.h>
#include "config.h"

// PubSubClient n'est pas thread-safe : seule mqttTask l'utilise. Les autres
// tâches ne font que lire isConnected().
class MQTTManager {
public:
    static void init();
    static void mqttTask(void *parameter);
    static bool isConnected();

private:
    static void callback(char *topic, byte *payload, unsigned int length);
    static void reconnect();
    static void publishHADiscovery();
    static void publishSettings();
    static void publishSchedule();
    static void publishDoorStates();

    static volatile bool connected;
};

#endif // MQTT_MANAGER_H
