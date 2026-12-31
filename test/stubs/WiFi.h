#pragma once
#include <esp_sntp.h>
#define WL_CONNECTED 3
struct FakeWiFi {
    int status() { return WL_CONNECTED; }
    int RSSI() { return -60; }
};
inline FakeWiFi WiFi;
struct WiFiClient {};
