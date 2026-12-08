#pragma once
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <map>
#include "config.h"
#include "common.h"

namespace sensors
{
    inline float getOffsetByRom(const String &rom) {
        for (const auto &sn : g_config.sensorNames)
            if (sn.rom == rom) return sn.offset;
        return 0.0;
    }

    inline String getNameByRom(const String &rom) {
        for (const auto &sn : g_config.sensorNames)
            if (sn.rom == rom) return sn.name;
        return "";
    }

    struct SensorBus {
        uint8_t pin;
        OneWire *oneWire;
        DallasTemperature *dt;
        int deviceCount = 0; 
    };

    // DHT-датчик (один на пин, даёт температуру + влажность)
    struct DhtSensor {
        uint8_t pin;
        DHT *dht;
        uint8_t sensorType; // DHT11 или DHT22
        float temperature = -127.0;
        float humidity = -1.0;
        unsigned long lastRead = 0;
        const unsigned long DHT_POLL_MS = 2500UL;
    };

    inline std::vector<SensorBus> buses;
    inline std::vector<DhtSensor> dhtSensors;
    inline std::map<String, float> tempCache;

    inline const unsigned long SENSOR_POLL_MS = 5000UL;
    inline const unsigned long CONVERSION_WAIT_MS = 1200UL;
    inline unsigned long lastRequestAt = 0;
    inline unsigned long conversionStartedAt = 0;
    inline bool conversionPending = false;

    inline void debugDumpSensorNames() {
        logf("DEBUG sensorNames:");
        for (const auto &sn : g_config.sensorNames) {
            logf("  rom=%s name=%s offset=%.1f", sn.rom.c_str(), sn.name.c_str(), sn.offset);
        }
        logf("DEBUG dhtSensors:");
        for (const auto &d : dhtSensors) {
            logf("  pin=%d temp=%.1f hum=%.1f", d.pin, d.temperature, d.humidity);
        }
    }

    inline void requestConversion() {
        for (auto &b : buses) {
            if (b.deviceCount > 0) b.dt->requestTemperatures();
        }
        conversionPending = true;
        conversionStartedAt = millis();
    }

    inline void updateCache() {
        tempCache.clear();
        for (auto &b : buses) {
            if (b.deviceCount == 0) continue;

            for (int i = 0; i < b.deviceCount; i++) {
                DeviceAddress addr;
                // Читаем адрес и температуру (в асинхронном режиме данные уже готовы)
                if (b.dt->getAddress(addr, i)) {
                    float t = b.dt->getTempC(addr);
                    if (t != DEVICE_DISCONNECTED_C) {
                        char romStr[17];
                        for (int j = 0; j < 8; j++) sprintf(romStr + (j * 2), "%02x", addr[j]);
                        String rom = String(romStr);
                        tempCache[rom] = round2(t + getOffsetByRom(rom));
                    }
                }
            }
        }
        conversionPending = false;
        lastRequestAt = millis();
    }

    inline void tick() {
        unsigned long now = millis();
        // DS18B20 — асинхронный опрос
        if (!conversionPending) {
            if (now - lastRequestAt >= SENSOR_POLL_MS) requestConversion();
        } else {
            if (now - conversionStartedAt >= CONVERSION_WAIT_MS) updateCache();
        }
        // DHT — циклический опрос (не быстрее 2.5 сек)
        for (auto &d : dhtSensors) {
            if (now - d.lastRead >= d.DHT_POLL_MS) {
                d.temperature = d.dht->readTemperature();
                d.humidity = d.dht->readHumidity();
                d.lastRead = now;
            }
        }
    }

    inline void begin() {
        buses.clear();
        for (const auto &ch : g_config.channels) {
            if (ch.type == "sensor") {
                if (ch.sensorType == "dht11" || ch.sensorType == "dht22") {
                    // DHT-датчик
                    bool exists = false;
                    for (const auto &d : dhtSensors) if (d.pin == ch.pin) { exists = true; break; }
                    if (exists) continue;
                    
                    DhtSensor d;
                    d.pin = ch.pin;
                    d.sensorType = (ch.sensorType == "dht22") ? DHT22 : DHT11;
                    d.dht = new DHT(ch.pin, d.sensorType);
                    d.dht->begin();
                    logf("DHT датчик на пине %d (%s)", ch.pin, ch.sensorType.c_str());
                    dhtSensors.push_back(d);
                } else {
                    // DS18B20 (по умолчанию)
                    bool exists = false;
                    for (const auto &b : buses) if (b.pin == ch.pin) exists = true;
                    if (exists) continue;

                    SensorBus b;
                    b.pin = ch.pin;
                    b.oneWire = new OneWire(ch.pin);
                    b.dt = new DallasTemperature(b.oneWire);
                    
                    // Инициализируем шину
                    b.dt->begin();
                    
                    // Даем железной подтяжке ESP8266 стабилизировать линию
                    delay(100);

                    // Ищем датчики (БЕЗ requestTemperatures!)
                    int count = b.dt->getDeviceCount();
                    logf("Шина DS18B20 на пине %d: найдено устройств = %d", ch.pin, count);
                    
                    b.deviceCount = count;
                    if (count > 0) {
                        b.dt->setWaitForConversion(false);
                    }
                    
                    buses.push_back(b);
                }
            }
        }
        if (!buses.empty()) requestConversion(); 

        debugDumpSensorNames(); // отладка: что загружено

        // Первый опрос DHT сразу
        for (auto &d : dhtSensors) {
            d.temperature = d.dht->readTemperature();
            d.humidity = d.dht->readHumidity();
            d.lastRead = millis();
            logf("DHT на пине %d: t=%.1f, h=%.1f%%", d.pin, d.temperature, d.humidity);
        }
    }

    inline float getTempByRom(const String &rom) {
        auto it = tempCache.find(rom);
        if (it != tempCache.end()) return it->second;
        // Поиск в DHT (rom = "DHT_13" или "DHT_13_h")
        if (rom.startsWith("DHT_")) {
            String pinStr = rom.substring(4);
            int underscore = pinStr.indexOf('_');
            if (underscore > 0) pinStr = pinStr.substring(0, underscore);
            uint8_t pin = pinStr.toInt();
            for (const auto &d : dhtSensors) {
                if (d.pin == pin) return d.temperature + getOffsetByRom(rom);
            }
        }
        return -127.0;
    }

    inline float getHumidityByRom(const String &rom) {
        if (rom.startsWith("DHT_")) {
            // Отрезаем суффикс _h если есть
            String pinStr = rom.substring(4);
            int underscore = pinStr.indexOf('_');
            if (underscore > 0) pinStr = pinStr.substring(0, underscore);
            uint8_t pin = pinStr.toInt();
            for (const auto &d : dhtSensors) {
                if (d.pin == pin) return d.humidity + getOffsetByRom(rom);
            }
        }
        return -1.0;
    }

    inline void readAll(JsonArray &arr) {
        // DS18B20
        for (auto &b : buses) {
            if (b.deviceCount == 0) continue;
            for (int i = 0; i < b.deviceCount; i++) {
                DeviceAddress addr;
                if (b.dt->getAddress(addr, i)) {
                    char romStr[17];
                    for (int j = 0; j < 8; j++) sprintf(romStr + (j * 2), "%02x", addr[j]);
                    float temp = getTempByRom(String(romStr));
                    if (temp != -127.0) {
                        JsonObject o = arr.createNestedObject();
                        o["id"] = romStr;
                        o["t"] = fmt2(temp);
                    }
                }
            }
        }
        // DHT
        for (auto &d : dhtSensors) {
            String id = "DHT_" + String(d.pin);
            float temp = getTempByRom(id);
            if (temp != -127.0) {
                JsonObject o = arr.createNestedObject();
                o["id"] = id;
                o["t"] = fmt2(temp);
            }
            float hum = getHumidityByRom(id + "_h");
            if (hum >= 0.0) {
                JsonObject o = arr.createNestedObject();
                o["id"] = id + "_h";
                o["t"] = fmt2(hum);
                o["h"] = fmt2(hum); // для удобства JS
            }
        }
    }

    inline void listAll(JsonArray &arr) {
        // DS18B20
        for (auto &b : buses) {
            if (b.deviceCount == 0) continue;
            for (int i = 0; i < b.deviceCount; i++) {
                DeviceAddress addr;
                if (b.dt->getAddress(addr, i)) {
                    char romStr[17];
                    for (int j = 0; j < 8; j++) sprintf(romStr + (j * 2), "%02x", addr[j]);
                    JsonObject o = arr.createNestedObject();
                    o["rom"] = romStr;
                    o["t"] = fmt2(getTempByRom(String(romStr)));
                    o["name"] = getNameByRom(String(romStr));
                }
            }
        }
        // DHT
        for (auto &d : dhtSensors) {
            String id = "DHT_" + String(d.pin);
            // Температура
            {
                float temp = getTempByRom(id);
                JsonObject o = arr.createNestedObject();
                o["rom"] = id;
                o["t"] = fmt2(temp);
                o["name"] = getNameByRom(id);
            }
            // Влажность
            {
                float hum = getHumidityByRom(id + "_h");
                JsonObject o = arr.createNestedObject();
                o["rom"] = id + "_h";
                o["t"] = fmt2(hum);
                o["name"] = getNameByRom(id + "_h");
            }
        }
    }
}