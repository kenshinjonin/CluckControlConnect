#pragma once
#include <Arduino.h>
#include <WiFi.h>
class PubSubClient {
public:
    PubSubClient(WiFiClient &) {}
    void setServer(const char *, int) {}
    void setCallback(void (*cb)(char *, byte *, unsigned int)) { callback = cb; }
    void setBufferSize(uint16_t size) { bufferSize = size; }
    void setSocketTimeout(int) {}
    bool connect(const char *, const char *, const char *, const char *, int, bool, const char *);
    bool connected();
    bool publish(const char *topic, const char *value, bool retained);
    void subscribe(const char *) {}
    void loop();

private:
    void (*callback)(char *, byte *, unsigned int) = nullptr;
    uint16_t bufferSize = 256;
};
