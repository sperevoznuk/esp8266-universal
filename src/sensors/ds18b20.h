#pragma once
#include <OneWire.h>
#include <DallasTemperature.h>
#include <vector>
#include <array>
#include <cstring>
#include <math.h>
#include "sensor_adapter.h"
#include "common.h"

namespace sensors {

// ============================================================================
// Адаптер DS18B20 (шина 1-Wire, OneWire + DallasTemperature).
// Даёт измерения kind="temp", unit="°C", id = hex-ROM датчика.
// Особенности:
//   - ROM-адреса кэшируются при скане (чтение значений без поиска 1-Wire);
//   - скан с ретраями (1-Wire чувствителен к прерываниям Wi-Fi);
//   - асинхронная конверсия (опрос раз в 5 с, чтение через 1.2 с).
// ============================================================================
class AdapterDS18B20 : public SensorAdapter {
public:
    ~AdapterDS18B20() override {
        delete _dt;
        delete _oneWire;
    }

    bool begin(uint8_t pin, const String& subtype) override {
        (void)subtype; // тип уже проверен реестром ("ds18b20")
        _pin = pin;
        _oneWire = new OneWire(pin);
        _dt = new DallasTemperature(_oneWire);

        _dt->begin();   // инициализация шины
        delay(100);     // даём подтяжке стабилизировать линию

        scanBus(true);  // поиск устройств с ретраями (заполняет _roms)
        if (_deviceCount > 0) requestConversion(); // первая конверсия сразу
        return true;
    }

    bool tick() override {
        unsigned long now = millis();
        if (!_conversionPending) {
            if (_deviceCount > 0 && now - _lastRequestAt >= SENSOR_POLL_MS) requestConversion();
            return false;
        }
        if (now - _conversionStartedAt < CONVERSION_WAIT_MS) return false;
        return updateCache();
    }

    void collect(std::vector<SensorValue>& out) override {
        for (size_t i = 0; i < _roms.size(); i++) {
            SensorValue v;
            v.id = romToHex(_roms[i]);
            v.kind = "temp";
            v.unit = "°C";
            v.haClass = "temperature";
            v.valid = (i < _temps.size()) && !isnan(_temps[i]);
            v.value = v.valid ? _temps[i] : NAN;
            out.push_back(v);
        }
    }

    int rescan() override {
        scanBus(false);
        // Поиск на шине сбрасывает текущую конверсию — запускаем её заново
        _conversionPending = false;
        if (_deviceCount > 0) requestConversion();
        return _deviceCount;
    }

    const char* adapterType() const override { return "ds18b20"; }

private:
    using RomAddress = std::array<uint8_t, 8>;

    static const unsigned long SENSOR_POLL_MS = 5000UL;
    static const unsigned long CONVERSION_WAIT_MS = 1200UL;
    static const unsigned long SCAN_RETRY_GAP_MS = 120UL;
    static const int SCAN_MAX_ATTEMPTS = 3;

    uint8_t _pin = 0;
    OneWire* _oneWire = nullptr;
    DallasTemperature* _dt = nullptr;
    std::vector<RomAddress> _roms;   // устройства, найденные при последнем скане
    std::vector<float> _temps;       // параллельно _roms; NAN = нет данных
    int _deviceCount = 0;
    bool _conversionPending = false;
    unsigned long _lastRequestAt = 0;
    unsigned long _conversionStartedAt = 0;

    static String romToHex(const RomAddress& addr) {
        char romStr[17];
        for (int j = 0; j < 8; j++) sprintf(romStr + (j * 2), "%02x", addr[j]);
        romStr[16] = '\0';
        return String(romStr);
    }

    void requestConversion() {
        _dt->requestTemperatures();
        _conversionPending = true;
        _conversionStartedAt = millis();
    }

    bool updateCache() {
        bool changed = false;
        for (size_t i = 0; i < _roms.size(); i++) {
            float t = _dt->getTempC(_roms[i].data());
            if (t == DEVICE_DISCONNECTED_C) {
                if (!isnan(_temps[i])) { _temps[i] = NAN; changed = true; }
            } else if (isnan(_temps[i]) || fabsf(_temps[i] - t) > 0.001f) {
                _temps[i] = t;
                changed = true;
            }
        }
        _conversionPending = false;
        _lastRequestAt = millis();
        return changed;
    }

    void scanBus(bool logAlways) {
        int prevCount = _deviceCount;
        std::vector<RomAddress> prevRoms = _roms;

        std::vector<RomAddress> found;
        for (int attempt = 1; attempt <= SCAN_MAX_ATTEMPTS; attempt++) {
            found.clear();
            DeviceAddress addr;
            _oneWire->reset_search();
            while (_oneWire->search(addr)) {
                if (!_dt->validAddress(addr)) continue; // CRC не сошёлся — пропускаем
                RomAddress a;
                memcpy(a.data(), addr, 8);
                found.push_back(a);
            }
            if (!found.empty()) break;
            if (attempt < SCAN_MAX_ATTEMPTS) delay(SCAN_RETRY_GAP_MS);
        }

        _roms = found;
        _deviceCount = (int)_roms.size();

        // Пересобираем кэш температур: значения выживших датчиков сохраняем
        std::vector<float> newTemps(_roms.size(), NAN);
        for (size_t i = 0; i < _roms.size(); i++) {
            for (size_t j = 0; j < prevRoms.size(); j++) {
                if (_roms[i] == prevRoms[j] && j < _temps.size()) { newTemps[i] = _temps[j]; break; }
            }
        }
        _temps = newTemps;

        if (_deviceCount > 0) _dt->setWaitForConversion(false);

        bool changed = (_deviceCount != prevCount) || (_roms != prevRoms);
        if (logAlways || changed) {
            logf("Шина DS18B20 на пине %d: найдено устройств = %d (было %d)", _pin, _deviceCount, prevCount);
        }
    }
};

// --- Регистрация типа в реестре датчиков ---
inline SensorAdapter* createDS18B20() { return new AdapterDS18B20(); }
inline SensorRegistrar registrarDS18B20("ds18b20", "DS18B20", createDS18B20);

} // namespace sensors
