#pragma once
#include <Arduino.h>
#include "sensor_adapter.h"
#include "sensor_registry.h"
#include "common.h"

namespace sensors {

// --- Хелперы состояния кнопки (схема id — внутри этого модуля) ---
inline String buttonId(uint8_t pin) {
    return "BTN_" + String(pin);
}

inline bool buttonPressed(uint8_t pin) {
    const SensorValue* v = findInput("button", pin); // без аллокации строк
    return (v != nullptr) && v->valid && v->value > 0.5f;
}

// ============================================================================
// Адаптер кнопки (бинарный вход, INPUT_PULLUP, активный уровень LOW).
// Измерение: id = "BTN_<pin>", kind = "button", value = 1 (нажата) / 0 (отпущена).
// Флаг input=true — значение не попадает в списки датчиков/правил по порогу.
// Есть программный антидребезг (DEBOUNCE_MS).
// ============================================================================
class AdapterButton : public SensorAdapter {
public:
    bool begin(uint8_t pin, const String& subtype) override {
        (void)subtype; // тип уже проверен реестром ("button")
        _pin = pin;
        pinMode(pin, INPUT_PULLUP);
        if (pin == 16) {
            // GPIO16 (D0) не имеет встроенной подтяжки — INPUT_PULLUP на нём не работает
            logf("ВНИМАНИЕ: GPIO16 (D0) без встроенной подтяжки — кнопке нужен внешний резистор (10к) к 3.3В");
        }
        _state = (digitalRead(pin) == LOW);
        _raw = _state;
        _rawChangedAt = millis();
        logf("Кнопка на пине %d инициализирована", pin);
        return true;
    }

    bool tick() override {
        bool raw = (digitalRead(_pin) == LOW);
        if (raw != _raw) {
            _raw = raw;
            _rawChangedAt = millis();
            return false;
        }
        if (raw != _state && millis() - _rawChangedAt >= DEBOUNCE_MS) {
            _state = raw;
            return true; // состояние изменилось
        }
        return false;
    }

    void collect(std::vector<SensorValue>& out) override {
        SensorValue v;
        v.id = buttonId(_pin);
        v.kind = "button";
        v.value = _state ? 1.0f : 0.0f;
        v.valid = true; // pin и input проставляет реестр (по типу канала)
        out.push_back(v);
    }

    const char* adapterType() const override { return "button"; }

private:
    static const unsigned long DEBOUNCE_MS = 40UL;

    uint8_t _pin = 0;
    bool _raw = false;
    bool _state = false;
    unsigned long _rawChangedAt = 0;
};

// --- Регистрация типа в реестре датчиков (channelType = "button") ---
inline SensorAdapter* createButton() { return new AdapterButton(); }
inline SensorRegistrar registrarButton("button", "Кнопка", createButton, "button");

} // namespace sensors
