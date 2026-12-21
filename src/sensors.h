#pragma once
// ============================================================================
// Фасад модуля датчиков (Sensor Adapter Pattern).
//
// Архитектура:
//   src/sensors/sensor_value.h    — SensorValue (id/kind/unit/haClass/value/valid)
//   src/sensors/sensor_adapter.h  — интерфейс SensorAdapter + реестр типов
//   src/sensors/sensor_registry.h — реестр: begin/tick/rescanAll/getValue/listAll/readAll
//   src/sensors/<type>.h          — адаптер конкретного типа датчика
//
// Чтобы добавить новый тип датчика:
//   1) создать src/sensors/<name>.h с наследником SensorAdapter и SensorRegistrar;
//   2) добавить сюда одну строку #include.
// Правила, MQTT, API и UI менять не нужно — они работают только с SensorValue.
// ============================================================================
#include "sensors/sensor_value.h"
#include "sensors/sensor_adapter.h"
#include "sensors/sensor_registry.h"

// --- Адаптеры датчиков (порядок не важен) ---
#include "sensors/ds18b20.h"
#include "sensors/dht.h"
#include "sensors/button.h"
