# Архитектура датчиков: Sensor Adapter Pattern

## Идея

Каждый тип датчика — отдельный файл-адаптер в `src/sensors/`.
Правила, MQTT, API и веб-интерфейс работают только с `SensorValue` (id / kind / unit / value) и **не знают**, какой именно датчик за этим стоит.
Добавление нового датчика не требует правок в `logic.h`, `mqtt.h`, `api.h`, `telemetry.h`, `config.h`, `config_json.h`, `webui_*.h`.

## Структура файлов

```
src/
  sensors.h                  // фасад: #include реестра + адаптеров (точка расширения)
  sensors/
    sensor_value.h           // SensorValue { id, kind, unit, haClass, value, valid }
    sensor_adapter.h         // интерфейс SensorAdapter + реестр типов + SensorRegistrar
    sensor_registry.h        // экземпляры адаптеров, кэш значений, begin/tick/rescanAll/getValue/listAll/readAll/typesJson
    ds18b20.h                // AdapterDS18B20 (OneWire/DallasTemperature) — тип "ds18b20"
    dht.h                    // AdapterDHT (DHT11/DHT22) — типы "dht11", "dht22"
    button.h                 // AdapterButton (бинарный вход) — тип "button" (channelType "button")
```

## Модель данных: `SensorValue`

Плоское пространство имён: **один id = одно измерение**.

| Поле | Назначение | Примеры |
|---|---|---|
| `id` | уникальный id измерения | `"282de93505000037"`, `"DHT_14"`, `"DHT_14_h"`, `"BTN_14"` |
| `name` | отображаемое имя: `sensorNames` → имя канала → `id` (проставляет реестр) | `"Улица"`, `"Кнопка"` |
| `kind` | вид величины (для правил/UI) | `"temp"`, `"hum"`, `"co2"` |
| `unit` | единица измерения | `"°C"`, `"%"`, `"ppm"` |
| `haClass` | device_class для Home Assistant | `"temperature"`, `"humidity"`, `"carbon_dioxide"` |
| `value` | значение (с учётом offset), `NAN` = нет данных | `-2.50` |
| `valid` | значение актуально | `true` / `false` |
| `input` | `true` — бинарный вход (кнопка): не попадает в `readAll`/`listAll` (списки датчиков/правил) | `false` |

`offset` из `sensorNames` применяется централизованно в реестре (`refreshValues()`), адаптеры отдают «сырые» значения.

## Интерфейс адаптера

```cpp
class SensorAdapter {
public:
    virtual ~SensorAdapter() {}
    virtual bool begin(uint8_t pin, const String& subtype) = 0; // инициализация железа
    virtual bool tick() = 0;        // неблокирующий опрос; true = значения обновились
    virtual void collect(std::vector<SensorValue>& out) = 0;     // все измерения (valid=true/false)
    virtual int  rescan() { return 0; } // перескан устройств (1-Wire — поиск, остальные — no-op)
    virtual const char* adapterType() const = 0;
};
```

Реестр (`sensor_registry.h`):
- `begin()` — создаёт адаптеры по каналам: `type == "sensor"` → тип из `Channel.sensorType`; `type == "button"` → адаптер `"button"`; `relay` пропускается (исполнитель, `channels.h`);
- `tick()` — опрос адаптеров + раз в минуту `rescanAll()` (первый скан — при старте, далее всегда раз в 60 с);
- `rescanAll()` — перескан всех адаптеров (таймер и кнопка «🔄 Найти» в блоке «Датчики»);
- `getValue(id)` → `float` или `NAN`; `isValid(id)`; `getKind/getUnit/getHaClass(id)` (работают и для кнопок: `BTN_<pin>`);
- `readAll(arr)` — JSON для `/api/status` (`id, t, kind, unit`), только валидные и не `input`;
- `listAll(arr)` — JSON для `/api/sensors` (`rom, t, name, kind, unit, valid`), без `input`;
- `typesJson()` — список типов-измерений (`channelType == "sensor"`) для `/api/sensor-types` (UI строит выпадающий список каналов).

## Как добавить новый датчик

1. Создать файл `src/sensors/<name>.h`:

```cpp
#pragma once
#include "sensor_adapter.h"
#include "common.h"

namespace sensors {

class AdapterMySensor : public SensorAdapter {
public:
    ~AdapterMySensor() override { /* освободить ресурсы */ }

    bool begin(uint8_t pin, const String& subtype) override {
        _pin = pin;
        // инициализация железа
        return true;
    }

    bool tick() override {
        // неблокирующий опрос; вернуть true, если значение изменилось
        return false;
    }

    void collect(std::vector<SensorValue>& out) override {
        SensorValue v;
        v.id = "MY_" + String(_pin);
        v.kind = "co2";
        v.unit = "ppm";
        v.haClass = "carbon_dioxide";
        v.valid = _hasValue;
        v.value = _hasValue ? _value : NAN;
        out.push_back(v);
    }

    const char* adapterType() const override { return "mysensor"; }

private:
    uint8_t _pin = 0;
    bool _hasValue = false;
    float _value = 0.0f;
};

inline SensorAdapter* createMySensor() { return new AdapterMySensor(); }
inline SensorRegistrar registrarMySensor("mysensor", "MySensor", createMySensor); // channelType по умолчанию "sensor"

} // namespace sensors
```

2. Добавить одну строку в `src/sensors.h`:
```cpp
#include "sensors/<name>.h"
```

Всё. Тип появится в выпадающем списке каналов (через `/api/sensor-types`), значения — в блоке «Датчики», в `/api/sensors`, в правилах (тип условия «Датчик»), в MQTT Discovery (unit/device_class из `SensorValue`) и в телеметрии.

## Бинарные входы (кнопки)

Кнопка — тоже датчик: `src/sensors/button.h` (`AdapterButton`), регистрируется типом `"button"` с `channelType = "button"`.

- `begin()`: `pinMode(INPUT_PULLUP)`, чтение начального состояния;
- `tick()`: чтение пина + программный антидребезг (`DEBOUNCE_MS = 40`), `true` при смене состояния;
- `collect()`: `SensorValue { id: "BTN_<pin>", kind: "button", value: 1/0, valid: true }`; `pin` и `input=true` проставляет реестр по типу канала (`channelType != "sensor"`);
- `rescan()` — no-op.

Потребители состояния используют хелперы из `button.h` (схема id инкапсулирована в адаптере):
```cpp
sensors::buttonPressed(pin);   // bool: нажата ли кнопка (по значению из реестра)
sensors::buttonId(pin);        // "BTN_<pin>"
```

Что это дало:
- `channels.h` больше не знает про кнопки (только реле-исполнители);
- правила (`condType == "button"`, `sourcePins`, AND/OR) и конфиг **не изменились** — сменился только источник состояния;
- `/api/status.buttons`, `/api/telemetry` и MQTT берут состояние из реестра;
- MQTT — единый механизм для всех значений реестра (`mqtt::publishSensorValues(force)`):
  топик `.../sensor/<id>/state`, payload: измерения — `%.2f`, `input=true` — `PRESSED`/`RELEASED`;
  при подключении и периодически (`mqttTempPeriod`) публикуются измерения, бинарные входы — при каждом изменении (нажатие/отпускание);
- MQTT Discovery — один цикл по `sensors::values`: `v.input` → `binary_sensor` (payload_on/off), иначе `sensor` (unit/device_class из `SensorValue`); имя — `v.name`;
- кнопки не попадают в `/api/sensors`, `/api/status.sensors`, `/api/sensor-types` и списки датчиков в правилах (флаг `input` / `channelType`).

## Что делает каждый адаптер

- **`ds18b20.h`** — шина 1-Wire: `OneWire` + `DallasTemperature`; ROM-адреса кэшируются при скане (значения читаются без поиска 1-Wire), скан с ретраями (3 попытки), асинхронная конверсия (опрос раз в 5 с, чтение через 1.2 с), `rescan()` ищет устройства заново и перезапускает конверсию. Измерение: `id = hex-ROM`, `kind = "temp"`, `unit = "°C"`.
- **`dht.h`** — один датчик на пин: опрос раз в 2.5 с, два измерения: `DHT_<pin>` (temp) и `DHT_<pin>_h` (hum). `rescan()` — no-op.
- **`button.h`** — кнопка (бинарный вход): `INPUT_PULLUP`, антидребезг 40 мс, `id = BTN_<pin>`, `kind = "button"`, `input = true`. `rescan()` — no-op.

## Замороженные разделы

HTTP-телеметрия (`src/telemetry.h`, `POST /api/telemetry/send`) **не развивается**. Она переведена на реестр датчиков минимально (только чтобы компилировалась и не ломалась).

## История

- Декабрь 2026 — кнопка переведена на Sensor Adapter Pattern (`src/sensors/button.h`, `input`/`channelType`, MQTT-публикация нажатий).
- Декабрь 2026 — Этап 2: реализован Sensor Adapter Pattern (этот документ), старые `getTempByRom/getHumidityByRom/tempCache` удалены.
- До этого (коммит `b3b3d27`): кэш ROM, ретраи скана, рескан раз в минуту, кнопка «Найти».
