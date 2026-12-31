// Arduino et FreeRTOS réduits à ce qu'utilise le firmware, sur horloge simulée.
// Les fonctions non inline sont définies dans test/test_door/test_main.cpp.
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>

#define HIGH 1
#define LOW 0
#define INPUT_PULLUP 5
#define OUTPUT 3
#define PI 3.1415926535897932
#define constrain(x, low, high) ((x) < (low) ? (low) : (x) > (high) ? (high) : (x))
typedef uint8_t byte;

int digitalRead(int pin);
void digitalWrite(int pin, int value);
inline void pinMode(int, int) {}
unsigned long millis();

struct FakeSerial {
    template <class... A> void printf(const char *, A...) {}
    template <class T> void println(T) {}
    template <class T> void print(T) {}
};
inline FakeSerial Serial;

struct FakeEsp {
    uint64_t getEfuseMac() { return 0x112233445566ULL; }
    void restart() {}
};
inline FakeEsp ESP;

class String : public std::string {
public:
    String(const char *s = "") : std::string(s) {}
    String(const std::string &s) : std::string(s) {}
    int indexOf(char c) const { size_t i = find(c); return i == npos ? -1 : (int)i; }
    String substring(int from, int to) const { return String(substr(from, to - from)); }
};
inline String operator+(const String &a, const char *b) { return String(std::string(a) + b); }
inline String operator+(const String &a, const String &b) { return String(std::string(a) + std::string(b)); }
inline String operator+(const String &a, int b) { return String(std::string(a) + std::to_string(b)); }

typedef struct FakeQueue *QueueHandle_t;
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
QueueHandle_t xQueueCreate(int length, int itemSize);
int xQueueSend(QueueHandle_t queue, const void *item, int wait);
int xQueueReceive(QueueHandle_t queue, void *item, int wait);
void vTaskDelay(uint32_t ms);
