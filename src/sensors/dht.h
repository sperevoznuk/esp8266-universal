#pragma once
#include <DHT.h>
#include <math.h>
#include "sensor_adapter.h"
#include "common.h"

namespace sensors {

// ============================================================================
// Адаптер DHT11/DHT22 (один датчик на пин, даёт температуру + влажность).
// Измерения:
//   "DHT_<pin>"   — kind="temp", unit="°C"
//   "DHT_<pin>_h" — kind="hum",  unit="%"
// ============================================================================
class AdapterDHT : public SensorAdapter {
public:
    ~AdapterDHT() override {
        delete _dht;
    }

    bool begin(uint8_t pin, const String& subtype) override {
        _pin = pin;
        _dhtType = (subtype == "dht22") ? DHT22 : DHT11;
        _dht = new DHT(pin, _dhtType);
        _dht->begin();

        readNow(); // первый замер сразу
        logf("DHT датчик на пине %d (%s): t=%.1f, h=%.1f%%", pin, subtype.c_str(), _temperature, _humidity);
        return true;
    }

    bool tick() override {
        if (millis() - _lastRead < DHT_POLL_MS) return false;
        return readNow();
    }

    void collect(std::vector<SensorValue>& out) override {
        SensorValue t;
        t.id = "DHT_" + String(_pin);
        t.kind = "temp";
        t.unit = "°C";
        t.haClass = "temperature";
        t.valid = (_temperature > -100.0f);
        t.value = t.valid ? _temperature : NAN;
        out.push_back(t);

        SensorValue h;
        h.id = "DHT_" + String(_pin) + "_h";
        h.kind = "hum";
        h.unit = "%";
        h.haClass = "humidity";
        h.valid = (_humidity >= 0.0f);
        h.value = h.valid ? _humidity : NAN;
        out.push_back(h);
    }

    const char* adapterType() const override { return (_dhtType == DHT22) ? "dht22" : "dht11"; }

private:
    static const unsigned long DHT_POLL_MS = 2500UL;

    uint8_t _pin = 0;
    uint8_t _dhtType = DHT11;
    DHT* _dht = nullptr;
    float _temperature = -127.0f;
    float _humidity = -1.0f;
    unsigned long _lastRead = 0;

    bool readNow() {
        float t = _dht->readTemperature();
        float h = _dht->readHumidity();
        bool changed = (fabsf(t - _temperature) > 0.001f) || (fabsf(h - _humidity) > 0.001f);
        _temperature = t;
        _humidity = h;
        _lastRead = millis();
        return changed;
    }
};

// --- Регистрация типов в реестре датчиков ---
inline SensorAdapter* createDHT() { return new AdapterDHT(); }
inline SensorRegistrar registrarDHT11("dht11", "DHT11", createDHT);
inline SensorRegistrar registrarDHT22("dht22", "DHT22", createDHT);

} // namespace sensors
