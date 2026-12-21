#pragma once
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <map>
#include <vector>
#include <array>
#include <cstring>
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

    using RomAddress = std::array<uint8_t, 8>;

    inline String romToHex(const RomAddress &addr) {
        char romStr[17];
        for (int j = 0; j < 8; j++) sprintf(romStr + (j * 2), "%02x", addr[j]);
        romStr[16] = '\0';
        return String(romStr);
    }

    struct SensorBus {
        uint8_t pin = 0;
        OneWire *oneWire = nullptr;
        DallasTemperature *dt = nullptr;
        int deviceCount = 0;
        // Адреса устройств, найденные при последнем скане шины.
        // Чтение значений идёт по этому списку — без поиска 1-Wire на каждый запрос.
        std::vector<RomAddress> roms;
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

    // Периодический рескан шин 1-Wire: первый — при старте, далее раз в минуту, всегда
    inline const unsigned long RESCAN_PERIOD_MS = 60000UL;
    inline const unsigned long SCAN_RETRY_GAP_MS = 120UL;
    inline const int SCAN_MAX_ATTEMPTS = 3;
    inline unsigned long nextScanAt = 0;

    inline void debugDumpSensorNames() {
        logf("DEBUG sensorNames:");
        for (const auto &sn : g_config.sensorNames) {
            logf("  rom=%s name=%s offset=%.1f", sn.rom.c_str(), sn.name.c_str(), sn.offset);
        }
        logf("DEBUG buses:");
        for (const auto &b : buses) {
            logf("  pin=%d devices=%d", b.pin, b.deviceCount);
            for (const auto &addr : b.roms) logf("    rom=%s", romToHex(addr).c_str());
        }
        logf("DEBUG dhtSensors:");
        for (const auto &d : dhtSensors) {
            logf("  pin=%d temp=%.1f hum=%.1f", d.pin, d.temperature, d.humidity);
        }
    }

    // Один проход поиска устройств на шине. Заполняет b.roms, возвращает количество найденных.
    inline int scanBusOnce(SensorBus &b) {
        b.roms.clear();
        DeviceAddress addr;
        b.oneWire->reset_search();
        while (b.oneWire->search(addr)) {
            if (!b.dt->validAddress(addr)) continue; // CRC не сошёлся — пропускаем
            RomAddress a;
            memcpy(a.data(), addr, 8);
            b.roms.push_back(a);
        }
        return (int)b.roms.size();
    }

    // Поиск с ретраями: 1-Wire чувствителен к прерываниям Wi-Fi,
    // один сбой поиска не должен приводить к «потере» датчиков.
    inline void scanBus(SensorBus &b, bool logAlways) {
        int prevCount = b.deviceCount;
        std::vector<RomAddress> prevRoms = b.roms;

        int found = 0;
        for (int attempt = 1; attempt <= SCAN_MAX_ATTEMPTS; attempt++) {
            found = scanBusOnce(b);
            if (found > 0) break;
            if (attempt < SCAN_MAX_ATTEMPTS) delay(SCAN_RETRY_GAP_MS);
        }

        b.deviceCount = found;
        if (found > 0) b.dt->setWaitForConversion(false);

        bool changed = (found != prevCount) || (b.roms != prevRoms);
        if (logAlways || changed) {
            logf("Шина DS18B20 на пине %d: найдено устройств = %d (было %d)", b.pin, found, prevCount);
        }
    }

    inline bool requestConversion() {
        bool any = false;
        for (auto &b : buses) {
            if (b.deviceCount > 0) { b.dt->requestTemperatures(); any = true; }
        }
        conversionPending = any;
        if (any) conversionStartedAt = millis();
        return any;
    }

    // Перескан всех шин 1-Wire. Возвращает суммарное количество найденных датчиков.
    // Вызывается по таймеру (раз в минуту) и по кнопке «Найти» в веб-интерфейсе.
    inline int rescanAll(bool logAlways = false) {
        int total = 0;
        bool anyDevices = false;
        for (auto &b : buses) {
            scanBus(b, logAlways);
            total += b.deviceCount;
            if (b.deviceCount > 0) anyDevices = true;
        }
        // Поиск на шине сбрасывает текущую конверсию — запускаем её заново
        conversionPending = false;
        if (anyDevices) requestConversion();
        return total;
    }

    inline void updateCache() {
        tempCache.clear();
        for (auto &b : buses) {
            if (b.deviceCount == 0) continue;
            for (const auto &addr : b.roms) {
                // Читаем температуру по адресу, найденному при скане (в асинхронном режиме данные уже готовы)
                float t = b.dt->getTempC(addr.data());
                if (t != DEVICE_DISCONNECTED_C) {
                    String rom = romToHex(addr);
                    tempCache[rom] = round2(t + getOffsetByRom(rom));
                }
            }
        }
        conversionPending = false;
        lastRequestAt = millis();
    }

    inline void tick() {
        unsigned long now = millis();

        // Периодический рескан шин 1-Wire (раз в минуту, всегда)
        if ((long)(now - nextScanAt) >= 0) {
            if (!conversionPending) {
                rescanAll(false);
                nextScanAt = millis() + RESCAN_PERIOD_MS;
            } else {
                nextScanAt = now + 500; // дождёмся завершения конверсии
            }
        }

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
        // Освобождаем ресурсы предыдущей инициализации (повторный вызов безопасен)
        for (auto &b : buses) { delete b.dt; delete b.oneWire; }
        buses.clear();
        for (auto &d : dhtSensors) { delete d.dht; }
        dhtSensors.clear();
        tempCache.clear();
        conversionPending = false;
        lastRequestAt = 0;

        for (const auto &ch : g_config.channels) {
            if (ch.type != "sensor") continue;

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
                for (const auto &b : buses) if (b.pin == ch.pin) { exists = true; break; }
                if (exists) continue;

                SensorBus b;
                b.pin = ch.pin;
                b.oneWire = new OneWire(ch.pin);
                b.dt = new DallasTemperature(b.oneWire);

                // Инициализируем шину
                b.dt->begin();

                // Даём железной подтяжке ESP8266 стабилизировать линию
                delay(100);

                // Поиск датчиков с ретраями (заполняет b.roms)
                scanBus(b, true);

                buses.push_back(b);
            }
        }

        // Если шины с датчиками есть — стартуем первую конверсию
        requestConversion();

        debugDumpSensorNames(); // отладка: что загружено

        // Первый опрос DHT сразу
        for (auto &d : dhtSensors) {
            d.temperature = d.dht->readTemperature();
            d.humidity = d.dht->readHumidity();
            d.lastRead = millis();
            logf("DHT на пине %d: t=%.1f, h=%.1f%%", d.pin, d.temperature, d.humidity);
        }

        // Следующий рескан — через минуту
        nextScanAt = millis() + RESCAN_PERIOD_MS;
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
            for (const auto &addr : b.roms) {
                String rom = romToHex(addr);
                float temp = getTempByRom(rom);
                if (temp != -127.0) {
                    JsonObject o = arr.createNestedObject();
                    o["id"] = rom;
                    o["t"] = fmt2(temp);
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
            for (const auto &addr : b.roms) {
                String rom = romToHex(addr);
                JsonObject o = arr.createNestedObject();
                o["rom"] = rom;
                o["t"] = fmt2(getTempByRom(rom));
                o["name"] = getNameByRom(rom);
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