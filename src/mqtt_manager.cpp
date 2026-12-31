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
#include "settings.h"
#include "power_monitor.h"
#include "task_utils.h"
#include <esp_timer.h>
#include <limits.h>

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
static const char *topic_voltage = DEVICE_ID "/voltage";
static const char *topic_peak_current = DEVICE_ID "/peak_current";
static const char *topic_settings_set = DEVICE_ID "/+/set";
static const char *topic_wifi = DEVICE_ID "/wifi/rssi";
static const char *topic_uptime = DEVICE_ID "/uptime";
static const char *topic_firmware = DEVICE_ID "/firmware";
static const char *topic_sunrise = DEVICE_ID "/sunrise";
static const char *topic_sunset = DEVICE_ID "/sunset";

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
};

// Derniers réglages publiés (INT_MIN : à publier)
static int publishedSettings[Settings::COUNT];
static int publishedPeakCurrent = INT_MIN;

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
        return;
    }

    // Réglage : DEVICE_ID/<id>/set
    char id[32];
    const char *start = topic + strlen(DEVICE_ID "/");
    snprintf(id, sizeof(id), "%.*s", (int)strcspn(start, "/"), start);
    const char *error = Settings::apply(id, value);
    if (error != nullptr) Serial.printf("Reglage %s refuse : %s\n", id, error);
    // Republie la valeur en vigueur : elle peut avoir été refusée ou bornée
    for (int i = 0; i < Settings::COUNT; i++) {
        if (strcmp(Settings::info(i).id, id) == 0) publishedSettings[i] = INT_MIN;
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
        mqttClient.subscribe(topic_settings_set);
        publishHADiscovery();
        // Les changements survenus pendant la coupure sont publiés par
        // publishDoorStates(), alertes comprises.
        for (DoorState &state : doorStates) state.published = nullptr;
        for (int &setting : publishedSettings) setting = INT_MIN;
        publishedPeakCurrent = INT_MIN;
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
            publishSettings();
            if (millis() - lastPublish > 60000) {
                char buffer[16];
                snprintf(buffer, sizeof(buffer), "%d", WiFi.RSSI());
                publishRetained(topic_wifi, buffer);
                // Compteur 64 bits : millis() repasse par zéro tous les 49,7 jours
                snprintf(buffer, sizeof(buffer), "%llu", (unsigned long long)(esp_timer_get_time() / 1000000));
                publishRetained(topic_uptime, buffer);
                publishSchedule();
                if (PowerMonitor::isAvailable()) {
                    snprintf(buffer, sizeof(buffer), "%d", PowerMonitor::getVoltage());
                    publishRetained(topic_voltage, buffer);
                }
                lastPublish = millis();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50)); // Assez court pour voir passer un appui sur le bouton
    }
}

// --- Publication d'une entité Home Assistant Discovery ---
// `fields` : champs JSON propres à l'entité, terminés par une virgule.
// L'échec est signalé : PubSubClient abandonne silencieusement tout paquet plus
// grand que son tampon, l'entité manquerait sans le moindre message d'erreur.
static void publishDiscovery(const char *component, const char *id, const String &name,
                             const char *stateTopic, const String &fields) {
    String topic = String("homeassistant/") + component + "/" DEVICE_ID "_" + id + "/config";
    String payload = String("{\"name\":\"") + name + "\",\"state_topic\":\"" + stateTopic + "\"," + fields +
                     "\"unique_id\":\"" DEVICE_ID "_" + id + "_001\",\"availability_topic\":\"" + topic_status +
                     "\",\"device\":{\"identifiers\":[\"" DEVICE_ID "_esp32_001\"],\"name\":\"Poulailler ESP32\","
                     "\"manufacturer\":\"DIY\",\"model\":\"ESP32 Poulailler\",\"sw_version\":\"" FIRMWARE_VERSION "\"}}";
    if (!publishRetained(topic.c_str(), payload.c_str())) {
        Serial.printf("Discovery %s non publie (%u octets, tampon %u)\n",
                      id, (unsigned)payload.length(), (unsigned)MQTT_BUFFER_SIZE);
    }
}

static void publishSettingDiscovery(const SettingInfo &s) {
    String base = String(DEVICE_ID "/") + s.id;
    String fields = String("\"command_topic\":\"") + base + "/set\",\"entity_category\":\"config\",\"icon\":\"" + s.icon + "\",";
    const char *component = "switch";
    switch (s.kind) {
        case SettingKind::Switch:
            break;
        case SettingKind::Number:
            component = "number";
            fields = fields + "\"min\":" + s.min + ",\"max\":" + s.max + ",\"step\":" + s.step +
                     ",\"unit_of_measurement\":\"" + s.unit + "\",\"mode\":\"box\",";
            break;
        case SettingKind::Time:
            component = "text";
            fields = fields + "\"min\":5,\"max\":5,\"pattern\":\"^(0[0-9]|1[01]):[0-5][0-9]$\",";
            break;
        case SettingKind::Select: {
            component = "select";
            fields = fields + "\"options\":[\"";
            for (const char *c = s.options; *c; c++) {
                char letter[] = {*c, '\0'};
                fields = fields + (*c == ',' ? "\",\"" : letter);
            }
            fields = fields + "\"],";
            break;
        }
    }
    publishDiscovery(component, s.id, String("Poulailler ") + s.name, base.c_str(), fields);
}

// Entités du capteur de courant : retirées de Home Assistant s'il est désactivé
static void publishPowerDiscovery() {
    if (Settings::get(Setting::CurrentSensor)) {
        publishDiscovery("sensor", "voltage", "Poulailler Tension", topic_voltage,
            "\"unit_of_measurement\":\"mV\",\"device_class\":\"voltage\",\"entity_category\":\"diagnostic\",");
        publishDiscovery("sensor", "peak_current", "Poulailler Courant max", topic_peak_current,
            "\"unit_of_measurement\":\"mA\",\"device_class\":\"current\",\"entity_category\":\"diagnostic\",");
    } else {
        publishRetained("homeassistant/sensor/" DEVICE_ID "_voltage/config", "");
        publishRetained("homeassistant/sensor/" DEVICE_ID "_peak_current/config", "");
    }
}

void MQTTManager::publishHADiscovery() {
    const char *diagnostic = "\"entity_category\":\"diagnostic\",";
    const char *onOff = "\"payload_on\":\"ON\",\"payload_off\":\"OFF\",";
    String limitSwitch = String(onOff) + "\"device_class\":\"door\",";

    // Le cover s'appuie sur poulailler/door/position (état réel de la porte).
    // Une position inconnue est transmise comme telle ("None") : via state_stopped,
    // Home Assistant afficherait « fermée » une porte bloquée pendant sa fermeture.
    publishDiscovery("cover", "door", "Porte Poulailler", topic_door_position,
        String("\"command_topic\":\"") + topic_cmd +
        "\",\"payload_open\":\"OPEN\",\"payload_close\":\"CLOSE\",\"payload_stop\":\"STOP\","
        "\"state_open\":\"OPEN\",\"state_closed\":\"CLOSED\",\"state_opening\":\"OPENING\","
        "\"state_closing\":\"CLOSING\",\"device_class\":\"garage\","
        "\"value_template\":\"{{ 'None' if value == 'UNKNOWN' else value }}\",");

    publishDiscovery("sensor", "wifi_rssi", "Poulailler WiFi RSSI", topic_wifi,
        String("\"unit_of_measurement\":\"dBm\",\"device_class\":\"signal_strength\",") + diagnostic);
    publishDiscovery("sensor", "uptime", "Poulailler Uptime", topic_uptime,
        String("\"unit_of_measurement\":\"s\",") + diagnostic);
    publishDiscovery("sensor", "firmware", "Poulailler Firmware", topic_firmware, diagnostic);
    publishDiscovery("sensor", "door_position", "Poulailler Position Porte", topic_door_position, "");
    publishDiscovery("binary_sensor", "limit_upper", "Poulailler Fin de course haut", topic_limit_switch_upper, limitSwitch);
    publishDiscovery("binary_sensor", "limit_lower", "Poulailler Fin de course bas", topic_limit_switch_lower, limitSwitch);
    publishDiscovery("binary_sensor", "button", "Poulailler Bouton poussoir", topic_button, onOff);
    publishDiscovery("sensor", "last_event", "Poulailler Dernier evenement", topic_last_event, "");
    publishDiscovery("sensor", "alert", "Poulailler Alerte", topic_alert, "");
    publishDiscovery("sensor", "sunrise", "Poulailler Heure d'ouverture", topic_sunrise,
        "\"icon\":\"mdi:weather-sunset-up\",");
    publishDiscovery("sensor", "sunset", "Poulailler Heure de fermeture", topic_sunset,
        "\"icon\":\"mdi:weather-sunset-down\",");

    for (int i = 0; i < Settings::COUNT; i++) publishSettingDiscovery(Settings::info(i));
}

// --- Publication des réglages qui ont changé ---
void MQTTManager::publishSettings() {
    char value[32];
    bool scheduleChanged = false;
    for (int i = 0; i < Settings::COUNT; i++) {
        int current = Settings::get(i);
        if (current == publishedSettings[i]) continue;
        Settings::format(i, value, sizeof(value));
        String topic = String(DEVICE_ID "/") + Settings::info(i).id;
        if (!publishRetained(topic.c_str(), value)) continue;
        publishedSettings[i] = current;
        if (i == (int)Setting::CurrentSensor) publishPowerDiscovery();
        else scheduleChanged = true;
    }
    if (scheduleChanged) publishSchedule(); // Les réglages peuvent décaler les horaires

    int peak = DoorController::getPeakCurrent();
    if (Settings::get(Setting::CurrentSensor) && !DoorController::getIsDoorMoving() && peak != publishedPeakCurrent) {
        snprintf(value, sizeof(value), "%d", peak);
        if (publishRetained(topic_peak_current, value)) publishedPeakCurrent = peak;
    }
}

// --- Publication de la version et des horaires effectifs ---
void MQTTManager::publishSchedule() {
    char buffer[8];
    publishRetained(topic_firmware, FIRMWARE_VERSION);
    TimeManager::formatTime(TimeManager::getSunriseMinutes(), buffer, sizeof(buffer));
    publishRetained(topic_sunrise, buffer);
    TimeManager::formatTime(TimeManager::getSunsetMinutes(), buffer, sizeof(buffer));
    publishRetained(topic_sunset, buffer);
}
