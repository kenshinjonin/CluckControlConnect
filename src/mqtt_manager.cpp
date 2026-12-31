/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * mqtt_manager.cpp
 * ----------------
 * Gère la connexion MQTT et l'intégration Home Assistant :
 *   - Connexion non bloquante avec nouvelle tentative périodique
 *   - Last Will Testament (poulailler/status online/offline)
 *   - Publication des états et souscription aux commandes
 *   - Home Assistant Discovery avec disponibilité
 *   - Client utilisé par la seule tâche mqttTask : aucun verrou nécessaire
 *
 * Les commandes reçues ne pilotent jamais le moteur directement : elles sont
 * déposées dans la file de DoorController.
 */

#include "mqtt_manager.h"
#include "config.h"
#include "door_controller.h"
#include "time_manager.h"
#include "task_utils.h"
#include <esp_timer.h>

// Clients MQTT et WiFi
static WiFiClient espClient;
static PubSubClient mqttClient(espClient);

volatile bool MQTTManager::connected = false;

// Identifiant client unique (suffixe dérivé de l'adresse MAC)
static char clientId[32] = "PoulaillerClient";

// Taille de tampon MQTT. Les messages de Home Assistant Discovery dépassent
// largement les 256 octets par défaut de PubSubClient, qui refuserait alors de
// les émettre sans le signaler : aucune entité n'apparaîtrait dans HA.
static const uint16_t MQTT_BUFFER_SIZE = 1024;

// Topics MQTT
static const char *topic_cmd = DEVICE_ID "/door/cmd";
static const char *topic_status = DEVICE_ID "/status";
static const char *topic_door_position = DEVICE_ID "/door/position";
static const char *topic_limit_switch_upper = DEVICE_ID "/door/limit_switch_upper";
static const char *topic_limit_switch_lower = DEVICE_ID "/door/limit_switch_lower";
static const char *topic_button = DEVICE_ID "/button/state";
static const char *topic_last_event = DEVICE_ID "/door/last_event";
static const char *topic_alert = DEVICE_ID "/alert";
static const char *topic_auto_mode = DEVICE_ID "/auto_mode";
static const char *topic_auto_mode_set = DEVICE_ID "/auto_mode/set";
static const char *topic_min_opening = DEVICE_ID "/min_opening";
static const char *topic_min_opening_set = DEVICE_ID "/min_opening/set";
static const char *topic_wifi = DEVICE_ID "/wifi/rssi";
static const char *topic_uptime = DEVICE_ID "/uptime";
static const char *topic_firmware = DEVICE_ID "/firmware";
static const char *topic_sunrise = DEVICE_ID "/sunrise";
static const char *topic_sunset = DEVICE_ID "/sunset";
static const char *topic_sunrise_offset = DEVICE_ID "/sunrise_offset";
static const char *topic_sunset_offset = DEVICE_ID "/sunset_offset";
static const char *topic_sunrise_offset_set = DEVICE_ID "/sunrise_offset/set";
static const char *topic_sunset_offset_set = DEVICE_ID "/sunset_offset/set";

// États de la porte, avec la dernière valeur reçue par le broker (nullptr : à publier).
// Les valeurs sont toutes des littéraux, conserver le pointeur suffit.
struct DoorState {
    const char *topic;
    const char *published;
};
static DoorState doorStates[] = {
    {topic_door_position, nullptr},
    {topic_limit_switch_upper, nullptr},
    {topic_limit_switch_lower, nullptr},
    {topic_button, nullptr},
    {topic_last_event, nullptr},
    {topic_alert, nullptr},
    {topic_auto_mode, nullptr},
};

// Publication retenue. Un envoi peut bloquer 10 s sur une liaison morte : le
// watchdog est réarmé à chaque message, une série ne provoque pas de redémarrage.
static bool publishRetained(const char *topic, const char *value) {
    esp_task_wdt_reset();
    return mqttClient.publish(topic, value, true);
}

void MQTTManager::init() {
    uint64_t mac = ESP.getEfuseMac();
    snprintf(clientId, sizeof(clientId), "poulailler-%04X%08X", (uint16_t)(mac >> 32), (uint32_t)mac);
    mqttClient.setServer(config.mqttServer, config.mqttPort);
    mqttClient.setCallback(callback);
    mqttClient.setBufferSize(MQTT_BUFFER_SIZE);
    // Délai court : l'attente du broker doit rester loin du délai du watchdog
    mqttClient.setSocketTimeout(2);
    // Pas de connexion ici : mqttTask s'en charge de façon non bloquante,
    // le système reste fonctionnel même si le broker est injoignable au boot
}

bool MQTTManager::isConnected() {
    return connected;
}

// --- Réception des commandes ---
void MQTTManager::callback(char *topic, byte *payload, unsigned int length) {
    // Le broker contrôle `length` : la copie est bornée par la taille du tampon
    // local, jamais par la longueur annoncée.
    char value[32];
    size_t copied = length < sizeof(value) - 1 ? length : sizeof(value) - 1;
    memcpy(value, payload, copied);
    value[copied] = '\0';

    if (strcmp(topic, topic_cmd) == 0) {
        if (strcmp(value, "OPEN") == 0) {
            DoorController::requestCommand(DoorCommand::Open);
        } else if (strcmp(value, "CLOSE") == 0) {
            DoorController::requestCommand(DoorCommand::Close);
        } else if (strcmp(value, "STOP") == 0) {
            DoorController::requestCommand(DoorCommand::Stop);
        }
    } else if (strcmp(topic, topic_auto_mode_set) == 0) {
        if (strcmp(value, "ON") == 0) DoorController::setAutoMode(true);
        else if (strcmp(value, "OFF") == 0) DoorController::setAutoMode(false);
    } else if (strcmp(topic, topic_min_opening_set) == 0) {
        int hours, minutes;
        char extra;
        if (sscanf(value, "%2d:%2d%c", &hours, &minutes, &extra) == 2 && hours >= 0 && minutes >= 0 && minutes < 60) {
            TimeManager::setMinOpening(hours * 60 + minutes);
        }
        publishSettings();
    } else if (strcmp(topic, topic_sunrise_offset_set) == 0 || strcmp(topic, topic_sunset_offset_set) == 0) {
        // Valeur vide ou non numérique ignorée : atoi() la lirait comme 0 et
        // écraserait le réglage enregistré en NVS.
        char *end;
        long minutes = strtol(value, &end, 10);
        if (end != value) {
            if (strcmp(topic, topic_sunrise_offset_set) == 0) TimeManager::setSunriseOffset(minutes);
            else TimeManager::setSunsetOffset(minutes);
        }
        publishSettings(); // Republie la valeur en vigueur, même si refusée
    }
}

// Tentative de connexion unique et non bloquante, au plus une fois toutes les 5 secondes.
void MQTTManager::reconnect() {
    static unsigned long lastAttemptTimestamp = 0;
    if (lastAttemptTimestamp != 0 && millis() - lastAttemptTimestamp < 5000) return;
    lastAttemptTimestamp = millis();

    if (WiFi.status() != WL_CONNECTED) return;

    // LWT : le broker publie "offline" sur poulailler/status si l'ESP32 disparaît
    if (mqttClient.connect(clientId, config.mqttUser, config.mqttPassword,
                           topic_status, 0, true, "offline")) {
        Serial.println("Connecte au broker MQTT");
        mqttClient.publish(topic_status, "online", true);
        // Un message vide retenu efface toute commande retenue par le broker :
        // sinon un OPEN publié un jour avec retain serait rejoué à chaque
        // reconnexion, porte ouverte en pleine nuit après une coupure WiFi.
        mqttClient.publish(topic_cmd, "", true);
        mqttClient.subscribe(topic_cmd);
        mqttClient.subscribe(topic_sunrise_offset_set);
        mqttClient.subscribe(topic_sunset_offset_set);
        mqttClient.subscribe(topic_auto_mode_set);
        mqttClient.subscribe(topic_min_opening_set);
        publishHADiscovery();
        publishSettings();
        // Les changements survenus pendant la coupure sont publiés par
        // publishDoorStates(), alertes comprises.
        for (DoorState &state : doorStates) state.published = nullptr;
    }
}

// --- Publication des états de la porte qui ont changé ---
void MQTTManager::publishDoorStates() {
    const char *current[] = { // Même ordre que doorStates
        DoorController::getDoorPosition(),
        digitalRead(config.upperLimitSwitchPinNumber) == LOW ? "ON" : "OFF",
        digitalRead(config.lowerLimitSwitchPinNumber) == LOW ? "ON" : "OFF",
        digitalRead(config.buttonPinNumber) == LOW ? "ON" : "OFF",
        DoorController::getLastEvent(),
        DoorController::getLastAlert(),
        DoorController::isAutoMode() ? "ON" : "OFF",
    };
    static_assert(sizeof(current) / sizeof(*current) == sizeof(doorStates) / sizeof(*doorStates), "un etat par topic");

    for (size_t i = 0; i < sizeof(current) / sizeof(*current); i++) {
        DoorState &state = doorStates[i];
        if (state.published != nullptr && strcmp(state.published, current[i]) == 0) continue;
        // Non mémorisé en cas d'échec : nouvel essai au tour suivant
        if (publishRetained(state.topic, current[i])) state.published = current[i];
    }
}

void MQTTManager::mqttTask(void *parameter) {
    esp_task_wdt_add(NULL);
    unsigned long lastPublish = 0;
    for (;;) {
        esp_task_wdt_reset();
        if (!mqttClient.connected()) reconnect();
        mqttClient.loop();
        connected = mqttClient.connected();

        if (connected) {
            publishDoorStates();
            if (millis() - lastPublish > 60000) {
                char buffer[16];
                snprintf(buffer, sizeof(buffer), "%d", WiFi.RSSI());
                publishRetained(topic_wifi, buffer);
                // Compteur 64 bits : millis() repasse par zéro tous les 49,7 jours
                snprintf(buffer, sizeof(buffer), "%llu", (unsigned long long)(esp_timer_get_time() / 1000000));
                publishRetained(topic_uptime, buffer);
                publishSettings();
                lastPublish = millis();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50)); // Assez court pour voir passer un appui sur le bouton
    }
}

// --- Publication d'un message de configuration Home Assistant Discovery ---
// L'échec de publication est signalé : PubSubClient abandonne silencieusement
// tout paquet plus grand que son tampon, ce qui rendrait l'intégration
// inopérante sans le moindre message d'erreur.
static void publishDiscovery(const char *component, const char *objectId, const String &payload) {
    String topic = String("homeassistant/") + component + "/" + objectId + "/config";
    if (!publishRetained(topic.c_str(), payload.c_str())) {
        Serial.printf("Discovery %s non publie (%u octets, tampon %u)\n",
                      objectId, (unsigned)payload.length(), (unsigned)MQTT_BUFFER_SIZE);
    }
}

// Publication des configurations Home Assistant Discovery.
void MQTTManager::publishHADiscovery() {
    String device = String("\"identifiers\":[\"" DEVICE_ID "_esp32_001\"],\"name\":\"Poulailler ESP32\","
                           "\"manufacturer\":\"DIY\",\"model\":\"ESP32 Poulailler\",\"sw_version\":\"") +
                    FIRMWARE_VERSION + "\"";
    String suffix = String(",\"availability_topic\":\"") + topic_status + "\",\"device\":{" + device + "}}";

    // Le cover s'appuie sur poulailler/door/position (état réel des fins de course).
    // Une position inconnue est transmise comme telle ("None") : via state_stopped,
    // Home Assistant afficherait « fermée » une porte bloquée pendant sa fermeture.
    publishDiscovery("cover", DEVICE_ID "_door",
        String("{\"name\":\"Porte Poulailler\",\"state_topic\":\"") + topic_door_position +
        "\",\"command_topic\":\"" + topic_cmd +
        "\",\"payload_open\":\"OPEN\",\"payload_close\":\"CLOSE\",\"payload_stop\":\"STOP\","
        "\"state_open\":\"OPEN\",\"state_closed\":\"CLOSED\",\"state_opening\":\"OPENING\","
        "\"state_closing\":\"CLOSING\",\"device_class\":\"garage\","
        "\"value_template\":\"{{ 'None' if value == 'UNKNOWN' else value }}\","
        "\"unique_id\":\"" DEVICE_ID "_door_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_wifi_rssi",
        String("{\"name\":\"Poulailler WiFi RSSI\",\"state_topic\":\"") + topic_wifi +
        "\",\"unit_of_measurement\":\"dBm\",\"device_class\":\"signal_strength\","
        "\"entity_category\":\"diagnostic\",\"unique_id\":\"" DEVICE_ID "_wifi_rssi_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_uptime",
        String("{\"name\":\"Poulailler Uptime\",\"state_topic\":\"") + topic_uptime +
        "\",\"unit_of_measurement\":\"s\",\"entity_category\":\"diagnostic\","
        "\"unique_id\":\"" DEVICE_ID "_uptime_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_firmware",
        String("{\"name\":\"Poulailler Firmware\",\"state_topic\":\"") + topic_firmware +
        "\",\"entity_category\":\"diagnostic\",\"unique_id\":\"" DEVICE_ID "_firmware_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_door_position",
        String("{\"name\":\"Poulailler Position Porte\",\"state_topic\":\"") + topic_door_position +
        "\",\"unique_id\":\"" DEVICE_ID "_door_position_001\"" + suffix);

    publishDiscovery("binary_sensor", DEVICE_ID "_limit_upper",
        String("{\"name\":\"Poulailler Fin de course haut\",\"state_topic\":\"") + topic_limit_switch_upper +
        "\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"device_class\":\"door\","
        "\"unique_id\":\"" DEVICE_ID "_limit_upper_001\"" + suffix);

    publishDiscovery("binary_sensor", DEVICE_ID "_limit_lower",
        String("{\"name\":\"Poulailler Fin de course bas\",\"state_topic\":\"") + topic_limit_switch_lower +
        "\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"device_class\":\"door\","
        "\"unique_id\":\"" DEVICE_ID "_limit_lower_001\"" + suffix);

    publishDiscovery("binary_sensor", DEVICE_ID "_button",
        String("{\"name\":\"Poulailler Bouton poussoir\",\"state_topic\":\"") + topic_button +
        "\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\","
        "\"unique_id\":\"" DEVICE_ID "_button_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_last_event",
        String("{\"name\":\"Poulailler Dernier evenement\",\"state_topic\":\"") + topic_last_event +
        "\",\"unique_id\":\"" DEVICE_ID "_last_event_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_alert",
        String("{\"name\":\"Poulailler Alerte\",\"state_topic\":\"") + topic_alert +
        "\",\"unique_id\":\"" DEVICE_ID "_alert_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_sunrise",
        String("{\"name\":\"Poulailler Heure d'ouverture\",\"state_topic\":\"") + topic_sunrise +
        "\",\"icon\":\"mdi:weather-sunset-up\",\"unique_id\":\"" DEVICE_ID "_sunrise_001\"" + suffix);

    publishDiscovery("sensor", DEVICE_ID "_sunset",
        String("{\"name\":\"Poulailler Heure de fermeture\",\"state_topic\":\"") + topic_sunset +
        "\",\"icon\":\"mdi:weather-sunset-down\",\"unique_id\":\"" DEVICE_ID "_sunset_001\"" + suffix);

    // Réglages modifiables depuis Home Assistant, conservés en NVS
    publishDiscovery("switch", DEVICE_ID "_auto_mode",
        String("{\"name\":\"Poulailler Mode automatique\",\"state_topic\":\"") + topic_auto_mode +
        "\",\"command_topic\":\"" + topic_auto_mode_set +
        "\",\"entity_category\":\"config\",\"icon\":\"mdi:home-automation\","
        "\"unique_id\":\"" DEVICE_ID "_auto_mode_001\"" + suffix);

    publishDiscovery("text", DEVICE_ID "_min_opening",
        String("{\"name\":\"Poulailler Pas d'ouverture avant\",\"state_topic\":\"") + topic_min_opening +
        "\",\"command_topic\":\"" + topic_min_opening_set +
        "\",\"min\":5,\"max\":5,\"pattern\":\"^(0[0-9]|1[01]):[0-5][0-9]$\","
        "\"entity_category\":\"config\",\"icon\":\"mdi:clock-start\","
        "\"unique_id\":\"" DEVICE_ID "_min_opening_001\"" + suffix);

    publishDiscovery("number", DEVICE_ID "_sunrise_offset",
        String("{\"name\":\"Poulailler Decalage ouverture\",\"state_topic\":\"") + topic_sunrise_offset +
        "\",\"command_topic\":\"" + topic_sunrise_offset_set +
        "\",\"min\":" + TIME_OFFSET_MIN + ",\"max\":" + TIME_OFFSET_MAX +
        ",\"step\":5,\"unit_of_measurement\":\"min\",\"mode\":\"box\","
        "\"entity_category\":\"config\",\"icon\":\"mdi:timer-outline\","
        "\"unique_id\":\"" DEVICE_ID "_sunrise_offset_001\"" + suffix);

    publishDiscovery("number", DEVICE_ID "_sunset_offset",
        String("{\"name\":\"Poulailler Decalage fermeture\",\"state_topic\":\"") + topic_sunset_offset +
        "\",\"command_topic\":\"" + topic_sunset_offset_set +
        "\",\"min\":" + TIME_OFFSET_MIN + ",\"max\":" + TIME_OFFSET_MAX +
        ",\"step\":5,\"unit_of_measurement\":\"min\",\"mode\":\"box\","
        "\"entity_category\":\"config\",\"icon\":\"mdi:timer-outline\","
        "\"unique_id\":\"" DEVICE_ID "_sunset_offset_001\"" + suffix);
}

// --- Publication des réglages et horaires effectifs ---
void MQTTManager::publishSettings() {
    char buffer[8];
    publishRetained(topic_firmware, FIRMWARE_VERSION);

    snprintf(buffer, sizeof(buffer), "%d", TimeManager::getSunriseOffset());
    publishRetained(topic_sunrise_offset, buffer);
    snprintf(buffer, sizeof(buffer), "%d", TimeManager::getSunsetOffset());
    publishRetained(topic_sunset_offset, buffer);

    TimeManager::formatTime(TimeManager::getSunriseMinutes(), buffer, sizeof(buffer));
    publishRetained(topic_sunrise, buffer);
    TimeManager::formatTime(TimeManager::getSunsetMinutes(), buffer, sizeof(buffer));
    publishRetained(topic_sunset, buffer);
    TimeManager::formatTime(TimeManager::getMinOpening(), buffer, sizeof(buffer));
    publishRetained(topic_min_opening, buffer);
}
