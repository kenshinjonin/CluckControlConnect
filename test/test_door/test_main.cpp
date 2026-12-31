// Vrai code de la porte, de l'heure et de MQTT, face à une porte, un broker et
// un Home Assistant simulés : pio test -e native
//
// Chaque scénario tourne dans un processus fils : l'état du firmware est
// statique, un fork() équivaut à un démarrage à froid.
#include <unity.h>
#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <sys/mman.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>

#include "../../src/config.cpp"
#include "../../src/door_controller.cpp"
#include "../../src/time_manager.cpp"
#include "../../src/mqtt_manager.cpp"
#include "../../src/settings.cpp"
#include "../../src/power_monitor.cpp"
#include "../../src/web_server.cpp"

void setUp() {}
void tearDown() {}

// --- Horloge ---
static uint64_t now = 0; // ms depuis le démarrage
static time_t bootTime = 0;
static bool clockSet = true;
unsigned long millis() { return now; }
extern "C" time_t time(time_t *out) noexcept {
    time_t t = (clockSet ? bootTime : 0) + now / 1000;
    if (out) *out = t;
    return t;
}
extern "C" int settimeofday(const struct timeval *, const struct timezone *) noexcept { return 0; }
void configTzTime(const char *tz, const char *) { setenv("TZ", tz, 1); tzset(); }

// --- Porte : course de 15 s, 0 = fermée, 1 = ouverte ---
static double pos = 0, obstacle = -1, sag = 0;
static bool pressed = false, upperBroken = false, motorWireCut = false;
static double slack = 0; // Corde déroulée sur un obstacle, en part de course
static int pins[40], motorStarts = 0;
static double forcedSeconds = 0; // Moteur alimenté contre une butée ou un obstacle
static bool isUp() { return pos >= 0.99; }
static bool isDown() { return pos <= 0.01; }
int digitalRead(int pin) {
    if (pin == config.buttonPinNumber) return !pressed;
    if (pin == config.upperLimitSwitchPinNumber) return !(isUp() && !upperBroken);
    return !isDown();
}
void digitalWrite(int pin, int value) {
    if (pin == config.motorEnablePinNumber && value && !pins[pin]) motorStarts++;
    pins[pin] = value;
}
static bool motorOn() { return pins[config.motorEnablePinNumber]; }
static void moveDoor() { // 1 ms
    if (!motorOn()) { pos = std::max(0.0, pos - sag / 1000); return; }
    bool up = pins[config.motorInput1PinNumber];
    if (motorWireCut) return;
    double next = pos + (up ? 1 : -1) / 15000.0;
    if (Settings::get(Setting::DoorType) == DOOR_ROPE) {
        // Montée plus lente que la descente ; la corde doit d'abord se retendre
        if (up && slack > 0) { slack -= 0.8 / 15000.0; return; }
        if (!up && next < std::max(obstacle, 0.0)) { slack += 1 / 15000.0; return; }
    }
    if (next > 1 || next < 0 || (!up && next < obstacle)) forcedSeconds += 0.001;
    else pos = next;
}

// --- Module INA219 ---
bool ina219Present = true;
int supplyMv = 12400;
int motorCurrentMa() {
    if (!motorOn()) return 5;
    if (motorWireCut) return 60;
    bool up = pins[config.motorInput1PinNumber];
    bool atEnd = up ? pos >= 0.9999 : pos <= 0.0001;
    if (atEnd && Settings::get(Setting::DoorType) == DOOR_ACTUATOR) return 60; // Vérin : il coupe lui-même son moteur
    if (Settings::get(Setting::DoorType) == DOOR_ROPE && slack > 0) return 150;
    bool stalled = atEnd || (!up && pos - 1 / 15000.0 < obstacle);
    return stalled ? 1500 : 400;
}

// --- Broker et cover Home Assistant (logique de homeassistant/components/mqtt/cover.py) ---
static bool brokerUp = true, linkUp = false;
static uint32_t publishDelay = 0;
static size_t largestMessage = 0;
static bool messageTooLarge = false;
static std::map<std::string, std::string> broker;
static std::deque<std::pair<std::string, std::string>> inbox;
static std::string ha = "unknown";
bool PubSubClient::connect(const char *, const char *, const char *, const char *, int, bool, const char *) { return linkUp = brokerUp; }
bool PubSubClient::connected() { return linkUp = linkUp && brokerUp; }
bool PubSubClient::publish(const char *topic, const char *value, bool) {
    if (publishDelay) vTaskDelay(publishDelay);
    size_t size = strlen(topic) + strlen(value) + 7;
    largestMessage = std::max(largestMessage, size);
    if (size > bufferSize) { messageTooLarge = true; return false; }
    if (!connected()) return false;
    if (*value) broker[topic] = value; else broker.erase(topic); // Message vide : efface le message retenu
    if (!strcmp(topic, DEVICE_ID "/door/position")) {
        const std::string &discovery = broker["homeassistant/cover/" DEVICE_ID "_door/config"];
        std::string p = value;
        if (p == "UNKNOWN" && discovery.find("'None' if value == 'UNKNOWN'") != std::string::npos) ha = "unknown";
        else if (p == "UNKNOWN") ha = (ha == "closed" || ha == "closing") ? "closed" : "open";
        else ha = p == "OPEN" ? "open" : p == "CLOSED" ? "closed" : p == "OPENING" ? "opening" : "closing";
    }
    return true;
}
void PubSubClient::loop() {
    while (connected() && !inbox.empty()) {
        auto message = inbox.front();
        inbox.pop_front();
        callback(&message.first[0], (byte *)&message.second[0], message.second.size());
    }
}

// --- Ordonnanceur coopératif ---
struct Task { ucontext_t context; uint64_t wake; std::vector<char> stack; uint64_t lastWdt; bool watched; };
static Task tasks[4];
static int taskCount = 0;
static ucontext_t mainContext;
static Task *current = nullptr;
static bool fastIdle = false; // Accélère les scénarios longs quand le moteur est à l'arrêt
static uint64_t worstWdtGap = 0;
void esp_task_wdt_reset() {
    if (!current) return;
    worstWdtGap = std::max(worstWdtGap, now - current->lastWdt);
    current->lastWdt = now;
}
void vTaskDelay(uint32_t ms) {
    if (!current) { now += ms; return; }
    if (fastIdle && ms == 50 && !motorOn()) ms = 30000;
    current->wake = now + ms;
    swapcontext(&current->context, &mainContext);
}
struct FakeQueue { std::deque<std::string> items; size_t length, size; };
QueueHandle_t xQueueCreate(int length, int size) { return new FakeQueue{{}, (size_t)length, (size_t)size}; }
int xQueueSend(QueueHandle_t q, const void *item, int) {
    if (q->items.size() >= q->length) return 0;
    q->items.emplace_back((const char *)item, q->size);
    return 1;
}
int xQueueReceive(QueueHandle_t q, void *item, int) {
    if (q->items.empty()) return 0;
    memcpy(item, q->items.front().data(), q->size);
    q->items.pop_front();
    return 1;
}
static void addTask(void (*entry)(void *)) {
    Task &t = tasks[taskCount++];
    t.stack.resize(1 << 18);
    getcontext(&t.context);
    t.context.uc_stack.ss_sp = t.stack.data();
    t.context.uc_stack.ss_size = t.stack.size();
    t.wake = t.lastWdt = now;
    makecontext(&t.context, (void (*)())entry, 1, nullptr);
}
static void run(double seconds) {
    uint64_t end = now + (uint64_t)(seconds * 1000);
    for (;;) {
        Task *next = std::min_element(tasks, tasks + taskCount, [](const Task &a, const Task &b) { return a.wake < b.wake; });
        uint64_t until = std::min(std::max(next->wake, now), end);
        if (motorOn() || sag > 0) for (; now < until; now++) moveDoor();
        now = until;
        if (now >= end) return;
        current = next;
        swapcontext(&mainContext, &next->context);
        current = nullptr;
    }
}
static void boot(const char *localTime, double position) {
    pos = position;
    configTzTime(config.timezone, "");
    struct tm t = {};
    strptime(localTime, "%Y-%m-%d %H:%M", &t);
    t.tm_isdst = -1;
    bootTime = mktime(&t);
    DoorController::init();
    Settings::init();
    TimeManager::init();
    MQTTManager::init();
    WebServerManager::init();
    addTask(DoorController::doorControlTask);
    addTask(TimeManager::updateTimeTask);
    addTask(MQTTManager::mqttTask);
    addTask(PowerMonitor::sensorTask);
}
static void press() { pressed = true; run(0.15); pressed = false; }
static std::string alertTopic() { return broker[DEVICE_ID "/alert"]; }

// Exécute le scénario dans un fils ; il renvoie "" ou la description de l'écart
static void scenario(std::function<std::string()> body) {
    char *shared = (char *)mmap(nullptr, 512, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    strcpy(shared, "le scenario a plante");
    if (fork() == 0) {
        std::string result = body();
        snprintf(shared, 512, "%s", result.c_str());
        _exit(0);
    }
    wait(nullptr);
    std::string result = shared;
    munmap(shared, 512);
    if (!result.empty()) TEST_FAIL_MESSAGE(result.c_str());
}
#define EXPECT(condition) \
    if (!(condition)) \
        return std::string(#condition) + " (ligne " + std::to_string(__LINE__) + ", pos " + std::to_string(pos) + ", HA " + ha + \
               ", alerte " + DoorController::getLastAlert() + ", demarrages " + std::to_string(motorStarts) + ")"

// Un jour par semaine sur un an, de midi à midi ; le dimanche tombe sur les
// deux changements d'heure (29 mars et 25 octobre)
void test_full_year() {
    scenario([]() -> std::string {
        fastIdle = true;
        boot("2026-01-03 12:00", 1);
        for (int week = 0; week < 51; week++) {
            for (int i = 0; i < 288; i++) {
                run(300);
                int t = TimeManager::getCurrentTimeMinutes(), open = TimeManager::getSunriseMinutes(), close = TimeManager::getSunsetMinutes();
                if (t >= open + 2 && t < close) EXPECT(isUp());
                if (t < open || t >= close + 2) EXPECT(isDown());
            }
            bootTime += 6 * 86400;
        }
        EXPECT(motorStarts == 2 * 51);
        EXPECT(forcedSeconds == 0);
        return "";
    });
}

void test_reboot_at_night_closes() {
    scenario([]() -> std::string {
        boot("2026-06-15 23:30", 0.5);
        run(30);
        EXPECT(isDown() && ha == "closed" && alertTopic() == "-");
        return "";
    });
}

// Une porte bloquée pendant la fermeture n'est jamais annoncée fermée
void test_jammed_closing() {
    scenario([]() -> std::string {
        boot("2026-06-15 22:10", 1);
        obstacle = 0.3;
        run(20 * 60);
        EXPECT(ha == "unknown" && alertTopic() == "DOOR_JAMMED" && motorStarts == 5); // 3 fermetures, 2 réouvertures
        fastIdle = true;
        run(5 * 3600); // Essais espacés, en nombre borné
        EXPECT(motorStarts == 8 && ha == "unknown" && alertTopic() == "DOOR_JAMMED");
        return "";
    });
}

void test_jam_recovers_at_night() {
    scenario([]() -> std::string {
        boot("2026-06-15 22:10", 1);
        obstacle = 0.3;
        run(20 * 60);
        obstacle = -1;
        run(31 * 60);
        EXPECT(isDown() && ha == "closed" && alertTopic() == "-");
        return "";
    });
}

void test_jam_cleared_by_hand() {
    scenario([]() -> std::string {
        boot("2026-06-15 22:10", 1);
        obstacle = 0.3;
        run(20 * 60);
        pos = 0;
        run(60);
        EXPECT(ha == "closed" && alertTopic() == "-");
        return "";
    });
}

// Fermeture bloquée : la porte rouvre avant de réessayer
void test_obstacle_reopens() {
    scenario([]() -> std::string {
        boot("2026-06-15 23:30", 1);
        obstacle = 0.3;
        run(45);
        EXPECT(isUp() && alertTopic() == "MOVEMENT_TIMEOUT");
        obstacle = -1;
        run(90);
        EXPECT(isDown() && alertTopic() == "-");
        return "";
    });
}

// De jour, une fermeture manuelle ratée rouvre et reste signalée
void test_obstacle_on_manual_close_by_day() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 1);
        run(10);
        obstacle = 0.3;
        DoorController::requestCommand(DoorCommand::Close);
        run(600);
        EXPECT(isUp() && alertTopic() == "MOVEMENT_TIMEOUT" && motorStarts == 2);
        return "";
    });
}

void test_manual_mode() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 1);
        run(10);
        inbox.push_back({DEVICE_ID "/auto_mode/set", "OFF"});
        DoorController::requestCommand(DoorCommand::Close);
        run(30);
        EXPECT(isDown() && broker[DEVICE_ID "/auto_mode"] == "OFF");
        fastIdle = true;
        run(30 * 3600); // Confinement : fermée le lendemain aussi
        EXPECT(isDown() && motorStarts == 1);
        fastIdle = false;
        Settings::init(); // Redémarrage : le mode est relu en NVS
        EXPECT(!Settings::get(Setting::AutoMode));
        inbox.push_back({DEVICE_ID "/auto_mode/set", "ON"});
        run(60);
        EXPECT(isUp());
        return "";
    });
}

void test_minimum_opening_time() {
    scenario([]() -> std::string {
        boot("2026-06-15 05:00", 0);
        run(10);
        inbox.push_back({DEVICE_ID "/min_opening/set", "07:30"});
        run(1);
        EXPECT(broker[DEVICE_ID "/min_opening"] == "07:30" && broker[DEVICE_ID "/sunrise"] == "07:30");
        for (const char *bad : {"", "abc", "7h30", "07:75", "07:300"}) inbox.push_back({DEVICE_ID "/min_opening/set", bad});
        run(2 * 3600 + 25 * 60);
        EXPECT(isDown() && Settings::get(Setting::MinOpening) == 450);
        run(10 * 60);
        EXPECT(isUp());
        inbox.push_back({DEVICE_ID "/min_opening/set", "00:00"});
        run(1);
        EXPECT(broker[DEVICE_ID "/sunrise"] == "05:46");
        return "";
    });
}

static void setAll(std::map<const char *, const char *> settings) {
    for (auto &s : settings) if (Settings::apply(s.first, s.second)) abort();
}

// Avec le capteur, le moteur s'arrête en moins d'une seconde sur l'obstacle
void test_obstacle_current() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 1);
        setAll({{"current_sensor", "ON"}, {"obstacle_current", "800"}});
        run(10);
        EXPECT(broker[DEVICE_ID "/peak_current"] == "0" && broker.count("homeassistant/sensor/" DEVICE_ID "_voltage/config"));
        obstacle = 0.3;
        DoorController::requestCommand(DoorCommand::Close);
        run(13);
        EXPECT(alertTopic() == "OBSTACLE_DETECTED" && forcedSeconds < 1 && motorOn() && pins[config.motorInput1PinNumber]);
        run(20);
        EXPECT(isUp() && broker[DEVICE_ID "/peak_current"] == "400");
        return "";
    });
}

// Corde : obstacle vu à la durée seulement, puis rembobinage avant de remonter
void test_rope_door() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 1);
        setAll({{"door_type", "Moteur et corde"}, {"current_sensor", "ON"}, {"obstacle_current", "100"}});
        run(10);
        obstacle = 0.3;
        DoorController::requestCommand(DoorCommand::Close);
        run(21);
        EXPECT(motorOn() && alertTopic() == "-"); // Pas de fausse surintensité à la descente
        setAll({{"obstacle_current", "800"}});
        run(35);
        EXPECT(isUp() && !motorOn() && motorStarts == 2);
        return "";
    });
}

// Vérin sans fin de course externe : arrivée vue à la chute du courant
void test_actuator_without_switches() {
    scenario([]() -> std::string {
        boot("2026-06-15 23:30", 0.5);
        setAll({{"auto_mode", "OFF"}, {"door_type", "Verin electrique"}, {"current_sensor", "ON"}, {"limit_switches", "OFF"}});
        run(5);
        EXPECT(ha != "closed" && ha != "open");
        setAll({{"auto_mode", "ON"}});
        run(60);
        EXPECT(pos < 0.001 && ha == "closed" && alertTopic() == "-" && motorStarts <= 2);
        DoorController::init(); // Redémarrage : position relue en NVS
        int starts = motorStarts;
        run(60);
        EXPECT(ha == "closed" && motorStarts == starts);

        // Fil du moteur coupé : jamais annoncée ouverte
        motorWireCut = true;
        DoorController::requestCommand(DoorCommand::Open);
        run(60);
        EXPECT(ha == "unknown" && alertTopic() == "MOVEMENT_TIMEOUT");

        // Capteur en panne : aucun mouvement à l'aveugle
        motorWireCut = false;
        ina219Present = false;
        run(10);
        starts = motorStarts;
        DoorController::requestCommand(DoorCommand::Open);
        run(10);
        EXPECT(motorStarts == starts && alertTopic() == "CURRENT_SENSOR_FAULT");
        return "";
    });
}

// Sans capteur de courant, l'option « sans fin de course » reste sans effet
void test_actuator_needs_sensor() {
    scenario([]() -> std::string {
        boot("2026-06-15 12:00", 1);
        setAll({{"door_type", "Verin electrique"}, {"limit_switches", "OFF"}});
        run(10);
        EXPECT(ha == "open");
        setAll({{"door_type", "Moteur et cremaillere"}, {"current_sensor", "ON"}});
        run(10);
        EXPECT(ha == "open");
        return "";
    });
}

void test_low_voltage_and_indicators() {
    scenario([]() -> std::string {
        boot("2026-06-15 12:00", 1);
        setAll({{"current_sensor", "ON"}, {"alert_led", "ON"}});
        supplyMv = 10800;
        run(8);
        EXPECT(alertTopic() == "-"); // Creux passager ignoré
        run(5);
        EXPECT(alertTopic() == "LOW_VOLTAGE");
        int on = 0, buzz = 0;
        for (int i = 0; i < 100; i++) { run(0.1); on += pins[config.alertLedPinNumber]; buzz += pins[config.alertBuzzerPinNumber]; }
        EXPECT(on > 40 && on < 60 && buzz == 0);
        supplyMv = 11100;
        run(5);
        EXPECT(alertTopic() == "LOW_VOLTAGE"); // Hystérésis
        supplyMv = 12000;
        run(5);
        EXPECT(alertTopic() == "-" && !pins[config.alertLedPinNumber]);
        setAll({{"current_sensor", "OFF"}});
        run(5);
        EXPECT(!broker.count("homeassistant/sensor/" DEVICE_ID "_voltage/config"));
        return "";
    });
}

void test_web_settings() {
    scenario([]() -> std::string {
        boot("2026-06-15 12:00", 1);
        run(5);
        WebServer &web = WebServerManager::server;
        EXPECT(web.request("/api/settings", HTTP_GET) == 200 && web.body.front() == '[' && web.body.back() == ']');
        for (int i = 0; i < Settings::COUNT; i++) EXPECT(web.body.find(std::string("\"options\":\"") + Settings::info(i).options + "\"}") != std::string::npos);
        EXPECT(web.request("/api/status", HTTP_GET) == 200 && web.body.back() == '}');
        EXPECT(web.request("/setting", HTTP_POST, {{"id", "max_travel"}, {"value", "40"}}) == 204);
        EXPECT(Settings::get(Setting::MaxTravel) == 40);
        run(1);
        EXPECT(broker[DEVICE_ID "/max_travel"] == "40");
        EXPECT(web.request("/setting", HTTP_POST, {{"id", "door_type"}, {"value", "Verin"}}) == 400);
        EXPECT(web.request("/setting", HTTP_POST, {{"id", "inconnu"}, {"value", "1"}}) == 400);
        DoorController::requestCommand(DoorCommand::Close);
        run(2);
        EXPECT(web.request("/setting", HTTP_POST, {{"id", "max_travel"}, {"value", "22"}}) == 400); // En mouvement
        web.csrfHeader = false;
        EXPECT(web.request("/setting", HTTP_POST, {{"id", "alert_led"}, {"value", "ON"}}) == 403);
        web.csrfHeader = true;
        web.goodPassword = false;
        EXPECT(web.request("/setting", HTTP_POST, {{"id", "alert_led"}, {"value", "ON"}}) == 401);
        EXPECT(!Settings::get(Setting::AlertLed));
        return "";
    });
}

// Un « fermer » manuel de nuit qui échoue est retenté
void test_manual_close_retries() {
    scenario([]() -> std::string {
        boot("2026-06-15 23:00", 0);
        run(10);
        DoorController::requestCommand(DoorCommand::Open);
        run(30);
        obstacle = 0.3;
        DoorController::requestCommand(DoorCommand::Close);
        run(30);
        EXPECT(alertTopic() == "MOVEMENT_TIMEOUT");
        obstacle = -1;
        run(120);
        EXPECT(isDown());
        return "";
    });
}

void test_manual_open_at_night_expires() {
    scenario([]() -> std::string {
        boot("2026-06-15 23:00", 0);
        run(10);
        inbox.push_back({DEVICE_ID "/door/cmd", "OPEN"});
        run(29 * 60);
        EXPECT(isUp());
        run(3 * 60);
        EXPECT(isDown());
        return "";
    });
}

void test_stop_at_night_expires() {
    scenario([]() -> std::string {
        boot("2026-06-15 23:00", 1);
        run(7);
        DoorController::requestCommand(DoorCommand::Stop);
        run(60);
        EXPECT(!isDown() && !motorOn() && ha == "unknown");
        run(31 * 60);
        EXPECT(isDown());
        return "";
    });
}

// De jour, une fermeture manuelle tient jusqu'au lendemain matin
void test_manual_close_by_day_holds() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 1);
        run(10);
        DoorController::requestCommand(DoorCommand::Close);
        fastIdle = true;
        run(19 * 3600);
        EXPECT(isDown());
        run(3600);
        EXPECT(isUp());
        return "";
    });
}

// Une alerte levée pendant une coupure MQTT arrive au retour du broker
void test_alert_survives_mqtt_outage() {
    scenario([]() -> std::string {
        boot("2026-06-15 22:10", 1);
        obstacle = 0.3;
        run(60);
        brokerUp = false;
        run(20 * 60);
        EXPECT(alertTopic() != "DOOR_JAMMED");
        brokerUp = true;
        run(10);
        EXPECT(alertTopic() == "DOOR_JAMMED" && ha == "unknown");
        return "";
    });
}

// Des envois réseau de 10 s ne retardent ni l'arrêt du moteur ni le watchdog
void test_slow_network_does_not_delay_motor() {
    scenario([]() -> std::string {
        publishDelay = 10000;
        boot("2026-06-15 23:30", 0.2);
        run(600);
        EXPECT(isDown() && forcedSeconds == 0);
        EXPECT(worstWdtGap < 30000);
        return "";
    });
}

void test_sagging_door_stops_motor() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 1);
        sag = 0.002;
        fastIdle = true;
        run(5 * 3600);
        EXPECT(motorStarts == 5 && alertTopic() == "DOOR_DRIFTING");
        return "";
    });
}

void test_broken_upper_switch_is_bounded() {
    scenario([]() -> std::string {
        boot("2026-06-15 10:00", 0);
        upperBroken = true;
        fastIdle = true;
        run(8 * 3600);
        EXPECT(motorStarts == 3 && alertTopic() == "DOOR_JAMMED");
        return "";
    });
}

void test_unknown_time_freezes_and_alerts() {
    scenario([]() -> std::string {
        clockSet = false;
        boot("2026-06-15 23:30", 1);
        run(240);
        EXPECT(alertTopic() == "-");
        run(120);
        EXPECT(alertTopic() == "TIME_UNKNOWN" && motorStarts == 0);
        clockSet = true; // NTP répond enfin
        run(180);
        EXPECT(isDown() && alertTopic() == "-");
        return "";
    });
}

void test_button() {
    scenario([]() -> std::string {
        boot("2026-06-15 12:00", 1);
        run(5);
        press();
        run(5);
        EXPECT(motorOn() && !pins[config.motorInput1PinNumber]);
        press(); // Arrêt d'urgence
        run(5);
        EXPECT(!motorOn() && !isUp() && !isDown());
        press(); // Repart dans l'autre sens
        run(20);
        EXPECT(isUp() && motorStarts == 2);
        return "";
    });
}

void test_mqtt_messages_fit_buffer() {
    scenario([]() -> std::string {
        boot("2026-06-15 12:00", 1);
        run(70);
        EXPECT(!messageTooLarge && largestMessage > 256);
        for (auto &message : broker) {
            if (message.first.rfind("homeassistant/", 0) != 0) continue;
            int depth = 0, quotes = 0;
            for (char c : message.second) { depth += (c == '{') - (c == '}'); quotes += c == '"'; }
            if (depth || quotes % 2) return "JSON invalide : " + message.first;
        }
        return "";
    });
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_full_year);
    RUN_TEST(test_reboot_at_night_closes);
    RUN_TEST(test_jammed_closing);
    RUN_TEST(test_jam_recovers_at_night);
    RUN_TEST(test_jam_cleared_by_hand);
    RUN_TEST(test_obstacle_reopens);
    RUN_TEST(test_obstacle_on_manual_close_by_day);
    RUN_TEST(test_obstacle_current);
    RUN_TEST(test_rope_door);
    RUN_TEST(test_actuator_without_switches);
    RUN_TEST(test_actuator_needs_sensor);
    RUN_TEST(test_low_voltage_and_indicators);
    RUN_TEST(test_web_settings);
    RUN_TEST(test_manual_mode);
    RUN_TEST(test_minimum_opening_time);
    RUN_TEST(test_manual_close_retries);
    RUN_TEST(test_manual_open_at_night_expires);
    RUN_TEST(test_stop_at_night_expires);
    RUN_TEST(test_manual_close_by_day_holds);
    RUN_TEST(test_alert_survives_mqtt_outage);
    RUN_TEST(test_slow_network_does_not_delay_motor);
    RUN_TEST(test_sagging_door_stops_motor);
    RUN_TEST(test_broken_upper_switch_is_bounded);
    RUN_TEST(test_unknown_time_freezes_and_alerts);
    RUN_TEST(test_button);
    RUN_TEST(test_mqtt_messages_fit_buffer);
    return UNITY_END();
}
