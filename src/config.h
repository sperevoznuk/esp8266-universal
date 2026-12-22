#pragma once
#include <Arduino.h>
#include <vector>
#include <stdio.h>

#define FW_VERSION          "1.1"
// Дата/время сборки берутся автоматически из __DATE__/__TIME__ (см. fwBuildTag())
#define AP_NAME_PREFIX      "ESP8266-Setup"
#define WIFI_CHECK_INTERVAL_MS  10000UL
#define PORTAL_START_TIMEOUT_MS 60000UL 
#define MAX_RULES           16
#define MAX_CASCADE_DEPTH   3

// Сырая метка сборки: "BUILD:Mmm dd yyyy HH:MM:SS" (строкой попадает в прошивку — по ней видно сборку;
// префикс BUILD: отличает её от прочих дат в бинарнике)
#define FW_BUILD_STAMP      "BUILD:" __DATE__ " " __TIME__

// Тег сборки прошивки из __DATE__/__TIME__: "YYYYMMDD-HHMM"
// Нужен, чтобы по версии в логе/UI и по имени файла конфига было понятно, от какой сборки он снят.
inline String fwBuildTag() {
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* d = FW_BUILD_STAMP + 6; // "Mmm dd yyyy HH:MM:SS" (после "BUILD:")
    int m = 1;
    for (int i = 0; i < 12; i++) {
        if (d[0] == months[i * 3] && d[1] == months[i * 3 + 1] && d[2] == months[i * 3 + 2]) { m = i + 1; break; }
    }
    int day = (d[4] == ' ') ? (d[5] - '0') : ((d[4] - '0') * 10 + (d[5] - '0'));
    const char* t = d + 12; // "HH:MM:SS"
    char buf[16];
    snprintf(buf, sizeof(buf), "%.4s%02d%02d-%c%c%c%c", d + 7, m, day, t[0], t[1], t[3], t[4]);
    return String(buf);
}

// Полная версия для логов/UI: "1.1 (20261222-0315)"
inline String fwVersionFull() {
    return String(FW_VERSION) + " (" + fwBuildTag() + ")";
}

// Версия для имени файла: "1.1-20261222-0315"
inline String fwVersionFile() {
    return String(FW_VERSION) + "-" + fwBuildTag();
}

struct Channel {
    String type; // "relay", "button", "sensor"
    uint8_t pin; 
    String name; 
    String sensorType = "ds18b20"; // "ds18b20" или "dht11" (только для type=="sensor")
};

struct Condition {
    String type;    // "sensor", "button", "relay"
    String rom;     // Только для sensor
    uint8_t pin;    // Только для button/relay
};

struct SensorCondition {
    String rom;
    float target;
    float hysteresis;
    bool mode;          // true = "≤" (нагрев/увлажнение), false = "≥" (охлаждение/осушение)
    String type = "temp"; // "temp" — температура, "hum" — влажность
    bool active = false; // Runtime: гистерезис каждого датчика (не сериализуется)
};

struct Rule {
    String id;
    bool enabled;   // Задается пользователем
    bool active;    // Вычисляется прошивкой (в JSON не сохраняется)
    bool prevEnabled = true; // Предыдущее состояние enabled (runtime, не сериализуется)
    String name;
    String condType; // "sensor", "button", "relay"
    String combine;  // "and" — все условия, "or" — любое условие
    std::vector<SensorCondition> sensors;   // 0-3 для type=="sensor"
    std::vector<uint8_t> sourcePins;        // 1-3 для type=="button" или "relay"
    std::vector<uint8_t> actuators; // Массив пинов реле
};

struct SensorNameEntry {
    String rom;
    String name;
    float offset = 0.0; 
};

struct Config {
    String deviceName;
    String serverUrl;
    uint16_t period = 0; // 0 = ручной режим (автоотправка отключена), иначе период в секундах
    uint16_t mqttTempPeriod = 30; // период публикации температур в MQTT, сек (1..3600)
    uint32_t configVersion = 0;

    bool mqttEnabled = false;
    String mqttServer = "";
    uint16_t mqttPort = 1883;
    String mqttUser = "";
    String mqttPass = "";

    std::vector<Channel> channels; 
    std::vector<Rule> rules;
    std::vector<SensorNameEntry> sensorNames;
};

inline Config g_config;
