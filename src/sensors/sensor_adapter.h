#pragma once
#include <Arduino.h>
#include <cstring>
#include <vector>
#include "sensor_value.h"

namespace sensors {

// ============================================================================
// Интерфейс адаптера датчика.
// Новый тип датчика = новый файл src/sensors/<name>.h:
//   1) наследник SensorAdapter;
//   2) регистрация типа через SensorRegistrar.
// Правила, MQTT, API и UI работают только с SensorValue (id/kind/unit/value),
// поэтому при добавлении датчика их менять не нужно.
// ============================================================================
class SensorAdapter {
public:
    virtual ~SensorAdapter() {}

    // Инициализация железа на пине. subtype — значение Channel.sensorType ("ds18b20", "dht11", ...)
    virtual bool begin(uint8_t pin, const String& subtype) = 0;

    // Неблокирующий опрос. Возвращает true, если значения обновились.
    virtual bool tick() = 0;

    // Отдаёт ВСЕ свои измерения (включая valid=false, если значение ещё не прочитано).
    virtual void collect(std::vector<SensorValue>& out) = 0;

    // Перескан устройств (для 1-Wire — поиск на шине; для простых датчиков — no-op).
    // Возвращает количество найденных устройств (для логов).
    virtual int rescan() { return 0; }

    // Имя типа (для логов)
    virtual const char* adapterType() const = 0;
};

// ============================================================================
// Реестр типов датчиков (заполняется статическими регистраторами адаптеров).
// Фиксированный массив — без выделения памяти на статической инициализации.
// ============================================================================
using SensorFactory = SensorAdapter* (*)();

struct SensorTypeInfo {
    const char* type;        // ключ = Channel.sensorType (для датчиков) или тип канала ("button")
    const char* label;       // человекочитаемое имя для UI
    SensorFactory factory;
    const char* channelType; // тип канала: "sensor" (измерение) или "button" (бинарный вход)
};

inline const int MAX_SENSOR_TYPES = 8;

struct SensorTypeRegistry {
    SensorTypeInfo items[MAX_SENSOR_TYPES];
    int count = 0;
};

// Function-local static: не зависит от порядка статических конструкторов
inline SensorTypeRegistry& typeRegistry() {
    static SensorTypeRegistry reg;
    return reg;
}

inline void registerType(const char* type, const char* label, SensorFactory factory, const char* channelType) {
    SensorTypeRegistry& reg = typeRegistry();
    for (int i = 0; i < reg.count; i++) {
        if (strcmp(reg.items[i].type, type) == 0) return; // уже зарегистрирован
    }
    if (reg.count >= MAX_SENSOR_TYPES) return;
    reg.items[reg.count].type = type;
    reg.items[reg.count].label = label;
    reg.items[reg.count].factory = factory;
    reg.items[reg.count].channelType = channelType;
    reg.count++;
}

inline const SensorTypeInfo* findSensorType(const String& type) {
    SensorTypeRegistry& reg = typeRegistry();
    for (int i = 0; i < reg.count; i++) {
        if (type == reg.items[i].type) return &reg.items[i];
    }
    return nullptr;
}

// Объявляется в файле адаптера: регистрирует тип при старте
struct SensorRegistrar {
    SensorRegistrar(const char* type, const char* label, SensorFactory factory, const char* channelType = "sensor") {
        registerType(type, label, factory, channelType);
    }
};

} // namespace sensors
