#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>
#include "config.h"
#include "common.h"
#include "sensor_adapter.h"

namespace sensors {

    // ========================================================================
    // Реестр экземпляров адаптеров (по одному на пин) и снимок значений
    // ========================================================================
    struct AdapterInstance {
        uint8_t pin;
        SensorAdapter* adapter;
        const char* channelType; // тип канала: "sensor" (измерение) или "button" (бинарный вход)
        String channelName;      // имя канала (fallback для отображаемого имени)
    };

    inline std::vector<AdapterInstance> adapters;
    inline std::vector<SensorValue> values; // снимок измерений всех адаптеров (с offset)

    // Периодический перескан датчиков: первый — при старте, далее раз в минуту, всегда
    inline const unsigned long RESCAN_PERIOD_MS = 60000UL;
    inline unsigned long nextRescanAt = 0;

    // --- Справочники из конфига ---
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

    // --- Служебное ---
    inline void clearAdapters() {
        for (auto &ai : adapters) delete ai.adapter;
        adapters.clear();
    }

    // Пересобрать снимок значений: collect() всех адаптеров + централизованный offset.
    // Реестр сам проставляет pin, input (по типу канала адаптера) и name:
    //   имя из sensorNames -> имя канала -> id
    inline void refreshValues() {
        values.clear();
        for (auto &ai : adapters) {
            size_t start = values.size();
            ai.adapter->collect(values);
            bool isInput = (strcmp(ai.channelType, "sensor") != 0);
            for (size_t i = start; i < values.size(); i++) {
                values[i].pin = ai.pin;
                values[i].input = isInput;
                values[i].name = ai.channelName;
            }
        }
        for (auto &v : values) {
            if (v.valid) v.value = round2(v.value + getOffsetByRom(v.id));
            String sn = getNameByRom(v.id);       // имя из «Имён датчиков» — приоритетнее
            if (sn.length() > 0) v.name = sn;
            if (v.name.length() == 0) v.name = v.id;
        }
    }

    // --- Поиск значения/метаданных по id ---
    inline const SensorValue* findValue(const String &id) {
        for (const auto &v : values) {
            if (v.id == id) return &v;
        }
        return nullptr;
    }

    // Поиск бинарного входа по виду и пину (без аллокации строк)
    inline const SensorValue* findInput(const char* kind, uint8_t pin) {
        for (const auto &v : values) {
            if (v.input && v.pin == pin && v.kind == kind) return &v;
        }
        return nullptr;
    }

    inline bool isValid(const String &id) {
        const SensorValue* v = findValue(id);
        return (v != nullptr) && v->valid;
    }

    inline float getValue(const String &id) {
        const SensorValue* v = findValue(id);
        if (!v || !v->valid) return NAN;
        return v->value;
    }

    inline String getKind(const String &id) {
        const SensorValue* v = findValue(id);
        return v ? v->kind : "";
    }

    inline String getUnit(const String &id) {
        const SensorValue* v = findValue(id);
        return v ? v->unit : "";
    }

    inline String getHaClass(const String &id) {
        const SensorValue* v = findValue(id);
        return v ? v->haClass : "";
    }

    // --- Инициализация по каналам конфига ---
    inline void begin() {
        clearAdapters();
        values.clear();

        for (const auto &ch : g_config.channels) {
            if (ch.type == "relay") continue; // реле — исполнитель, не датчик

            // Один адаптер на пин
            bool exists = false;
            for (const auto &ai : adapters) if (ai.pin == ch.pin) { exists = true; break; }
            if (exists) continue;

            // Тип канала "sensor" → адаптер по Channel.sensorType; "button" → адаптер "button"
            String adapterKey;
            if (ch.type == "sensor") {
                adapterKey = ch.sensorType.length() > 0 ? ch.sensorType : String("ds18b20");
            } else if (ch.type == "button") {
                adapterKey = "button";
            } else {
                logf("Неизвестный тип канала '%s' на пине %d — пропуск", ch.type.c_str(), ch.pin);
                continue;
            }

            const SensorTypeInfo* info = findSensorType(adapterKey);
            if (!info) {
                logf("Неизвестный тип датчика '%s' на пине %d — пропуск", adapterKey.c_str(), ch.pin);
                continue;
            }
            if (ch.type != info->channelType) {
                logf("Тип '%s' не подходит для канала '%s' (пин %d) — пропуск", adapterKey.c_str(), ch.type.c_str(), ch.pin);
                continue;
            }

            SensorAdapter* a = info->factory();
            if (!a) continue;

            if (!a->begin(ch.pin, adapterKey)) {
                logf("Не удалось инициализировать '%s' на пине %d", adapterKey.c_str(), ch.pin);
                delete a;
                continue;
            }

            logf("Датчик '%s' на пине %d инициализирован", adapterKey.c_str(), ch.pin);
            adapters.push_back({ ch.pin, a, info->channelType, ch.name });
        }

        refreshValues();

        // Следующий (периодический) перескан — через минуту
        nextRescanAt = millis() + RESCAN_PERIOD_MS;
    }

    // Принудительный перескан всех адаптеров (таймер и кнопка «Найти»).
    // Возвращает суммарное количество найденных устройств.
    inline int rescanAll(bool logAlways = false) {
        int total = 0;
        for (auto &ai : adapters) total += ai.adapter->rescan();
        refreshValues();
        if (logAlways) logf("Рескан датчиков: найдено устройств = %d", total);
        return total;
    }

    inline void tick() {
        bool changed = false;
        for (auto &ai : adapters) {
            if (ai.adapter->tick()) changed = true;
        }

        unsigned long now = millis();
        if ((long)(now - nextRescanAt) >= 0) {
            nextRescanAt = now + RESCAN_PERIOD_MS;
            rescanAll(false);
            return; // rescanAll сам обновил values
        }

        if (changed) refreshValues();
    }

    // --- Сериализация для API/UI ---
    // Доступные типы датчиков (из реестра адаптеров) — для выпадающего списка в UI.
    // Только измерения (channelType == "sensor"): бинарные входы (кнопки) в этот список не входят.
    inline String typesJson() {
        DynamicJsonDocument doc(512);
        JsonArray arr = doc.to<JsonArray>();
        SensorTypeRegistry& reg = typeRegistry();
        for (int i = 0; i < reg.count; i++) {
            if (strcmp(reg.items[i].channelType, "sensor") != 0) continue;
            JsonObject o = arr.createNestedObject();
            o["type"] = reg.items[i].type;
            o["label"] = reg.items[i].label;
        }
        String out;
        serializeJson(doc, out);
        return out;
    }

    // Текущие значения датчиков (только valid и не бинарные входы) — для /api/status
    inline void readAll(JsonArray &arr) {
        for (const auto &v : values) {
            if (!v.valid || v.input) continue;
            JsonObject o = arr.createNestedObject();
            o["id"] = v.id;
            o["t"] = fmt2(v.value);
            o["kind"] = v.kind;
            o["unit"] = v.unit;
        }
    }

    // Все известные измерения датчиков (включая ещё не прочитанные) — для /api/sensors
    inline void listAll(JsonArray &arr) {
        for (const auto &v : values) {
            if (v.input) continue;
            JsonObject o = arr.createNestedObject();
            o["rom"] = v.id;
            o["t"] = v.valid ? fmt2(v.value) : String("-127.00");
            o["name"] = getNameByRom(v.id);
            o["kind"] = v.kind;
            o["unit"] = v.unit;
            o["valid"] = v.valid;
        }
    }

} // namespace sensors
