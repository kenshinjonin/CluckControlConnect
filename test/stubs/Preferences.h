#pragma once
#include <map>
#include <string>
struct Preferences {
    void begin(const char *, bool) {}
    int getInt(const char *key, int value) { return data.count(key) ? data[key] : value; }
    void putInt(const char *key, int value) { data[key] = value; }
    static inline std::map<std::string, int> data;
};
