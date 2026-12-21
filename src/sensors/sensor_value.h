#pragma once
#include <Arduino.h>
#include <math.h>

namespace sensors {

// Одно измерение датчика.
// Плоское пространство имён: один id = одно значение.
//   DS18B20 : "282de93505000037"        (temp)
//   DHT     : "DHT_14" (temp), "DHT_14_h" (hum)
//   новые   : "CO2_5" (co2), и т.п.
struct SensorValue {
    String id;       // уникальный идентификатор измерения
    String name;     // отображаемое имя: sensorNames -> имя канала -> id (проставляет реестр)
    String kind;     // "temp" | "hum" | "co2" | "button" | ...
    String unit;     // "°C" | "%" | "ppm" | ""
    String haClass;  // device_class для Home Assistant ("temperature", "humidity", ...)
    float  value = NAN;  // значение с учётом offset (NAN = нет данных)
    bool   valid = false;
    bool   input = false; // true = бинарный вход (кнопка): не попадает в списки датчиков/правил по порогу
    uint8_t pin = 255;    // пин адаптера (заполняется реестром — для быстрого поиска по пину)
};

} // namespace sensors
