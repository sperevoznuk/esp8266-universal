# План рефакторинга датчиков: Sensor Adapter Pattern

## Дата
Декабрь 2026

## Цель
Вынести логику датчиков в отдельные классы-адаптеры, чтобы добавление нового датчика (например, CO₂) сводилось к созданию одного файла без правки существующего кода.

---

## Текущая архитектура (проблема)

Всё в одном файле `src/sensors.h`:
- `SensorBus` + `DhtSensor` — две независимые структуры
- `begin()`, `tick()`, `readAll()`, `listAll()`, `getTempByRom()`, `getHumidityByRom()` — оперируют обеими структурами вперемешку
- Добавление нового датчика требует правки `sensors.h`, иногда `logic.h`, `config.h`, `config_json.h`, веб-интерфейса

---

## Предлагаемая архитектура

```
src/
  sensors/
    sensor_base.h     // Интерфейс SensorAdapter + SensorValue
    adapter_ds18b20.h // DS18B20 (OneWire/DallasTemperature)
    adapter_dht.h     // DHT11/DHT22
  sensors.h           // Фасад (остаётся для обратной совместимости)
```

---

## 1. sensor_base.h — интерфейс

```cpp
struct SensorValue {
    String id;      // "DHT_13", "28a4c3...", "CO2_5"
    float value;    // значение с учётом offset
    String unit;    // "°C", "%", "ppm"
    String type;    // "temp", "hum", "co2" — для правил
};

class SensorAdapter {
public:
    virtual ~SensorAdapter() = default;
    virtual bool begin(uint8_t pin, const String& subtype) = 0;
    virtual void tick() = 0;
    virtual std::vector<SensorValue> readValues() = 0;
    virtual String getAdapterType() = 0; // "ds18b20", "dht11", "mhz19b"
};
```

Ограничения:
- Только pin-based датчики (I2C не предусматривать)
- CO₂ будет отдельным типом (type="co2") как сейчас humidity (type="hum")

---

## 2. adapter_ds18b20.h — DS18B20

Перенести из sensors.h:
- `SensorBus` структура
- `std::vector<SensorBus> buses`
- `tempCache`
- Логика `requestConversion()`, `updateCache()`
- `begin()` — инициализирует шину, ищет устройства
- `tick()` — асинхронный опрос каждые ~5 сек
- `readValues()` → возвращает:
  - `{ rom, temp + offset, "°C", "temp" }` для каждого датчика

---

## 3. adapter_dht.h — DHT11/DHT22

Перенести из sensors.h:
- `DhtSensor` структура
- `std::vector<DhtSensor> dhtSensors`
- `begin()` — инициализирует DHT
- `tick()` — опрос каждые ~2.5 сек
- `readValues()` → возвращает:
  - `{ "DHT_" + pin, temp + offset, "°C", "temp" }`
  - `{ "DHT_" + pin + "_h", hum + offset, "%", "hum" }`

---

## 4. sensors.h — фасад

Остаётся в корне src/ для обратной совместимости:

```cpp
namespace sensors {
    inline std::vector<SensorAdapter*> adapters;
    inline std::map<String, float> valueCache;  // id → value (с offset)
    
    void begin();    // создаёт адаптеры по channel.sensorType
    void tick();     // вызывает tick() адаптеров + обновляет valueCache
    
    float getTempByRom(id);      // поиск в valueCache
    float getHumidityByRom(id);  // поиск в valueCache
    
    void readAll(JsonArray& arr);   // из valueCache
    void listAll(JsonArray& arr);   // из valueCache
    
    // getNameByRom, getOffsetByRom — без изменений
}
```

---

## 5. Что НЕ меняется

| Файл | Причина |
|------|--------|
| `config.h` | Уже есть `sensorType` |
| `config_json.h` | Уже сериализует/десериализует |
| `logic.h` | Использует `sensors::getTempByRom/getHumidityByRom` |
| `mqtt.h` | Использует те же функции |
| `telemetry.h` | Использует те же функции |
| `webui_*.h` | Не меняется |

---

## 6. Добавление нового датчика (например, CO₂ MH-Z19B)

1. Создать `src/sensors/adapter_co2.h`
2. Реализовать `SensorAdapter`:
```cpp
class AdapterCO2 : public SensorAdapter {
    bool begin(uint8_t pin, const String& subtype) override;
    void tick() override;
    std::vector<SensorValue> readValues() override;
    String getAdapterType() override { return "mhz19b"; }
};
```
3. Добавить `#include` и создание адаптера в `sensors.h::begin()`
4. Добавить `sensorType = "mhz19b"` в dropdown веб-интерфейса

Больше ничего не трогать!

---

## 7. Оценка изменений

| Файл | Действие |
|------|----------|
| `src/sensors/sensor_base.h` | Создать (новый) |
| `src/sensors/adapter_ds18b20.h` | Создать (вынести из sensors.h) |
| `src/sensors/adapter_dht.h` | Создать (вынести из sensors.h) |
| `src/sensors.h` | Переписать как фасад |
| `src/sketch_oct23b.ino` | Может потребоваться include адаптеров (если sensors.h не включает их) |

---

## 8. Риски

- Виртуальные функции на ESP8266 → небольшой оверхед по Flash (+~0.5-1%) и RAM (vtable pointer на адаптер)
- Нужно протестировать все существующие функции после рефакторинга
- Миграция конфига с DHT_D → DHT_ уже сделана, дополнительная не нужна
