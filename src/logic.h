#pragma once
#include "config.h"
#include "channels.h"
#include "sensors.h"
#include "common.h"
#include "mqtt.h"

namespace logic {

    // Оценка одного датчика с собственным гистерезисом
    inline bool evaluateSensorCond(SensorCondition& sc) {
        float val;
        if (sc.type == "hum") {
            val = sensors::getHumidityByRom(sc.rom);
            logf("DEBUG: sensorCond type=hum rom=%s val=%.1f target=%.1f hyst=%.1f mode=%d active=%d", 
                sc.rom.c_str(), val, sc.target, sc.hysteresis, sc.mode, sc.active);
            if (val < 0.0) {
                logf("DEBUG: sensorCond FAILSAFE (val<0) -> true");
                return true;
            }
        } else {
            val = sensors::getTempByRom(sc.rom);
            logf("DEBUG: sensorCond type=temp rom=%s val=%.1f target=%.1f hyst=%.1f mode=%d active=%d", 
                sc.rom.c_str(), val, sc.target, sc.hysteresis, sc.mode, sc.active);
            if (val == -127.0) {
                logf("DEBUG: sensorCond FAILSAFE (val=-127) -> true");
                return true;
            }
        }

        if (sc.mode) {
            // "≤" режим: включает когда val опустилась до target-hyst, выключает когда val поднялась до target+hyst
            if (sc.active) {
                bool result = val < (sc.target + sc.hysteresis);
                logf("DEBUG: sensorCond result=%d (active, val < target+hyst)", result);
                return result;
            } else {
                bool result = val <= (sc.target - sc.hysteresis);
                logf("DEBUG: sensorCond result=%d (inactive, val <= target-hyst)", result);
                return result;
            }
        } else {
            // "≥" режим: включает когда val поднялась до target+hyst, выключает когда val опустилась до target-hyst
            if (sc.active) {
                bool result = val > (sc.target - sc.hysteresis);
                logf("DEBUG: sensorCond result=%d (active, val > target-hyst)", result);
                return result;
            } else {
                bool result = val >= (sc.target + sc.hysteresis);
                logf("DEBUG: sensorCond result=%d (inactive, val >= target+hyst)", result);
                return result;
            }
        }
    }

    // Вычисление одного правила
    inline bool evaluateCondition(const Rule& r) {
        bool isOr = (r.combine == "or");

        if (r.condType == "sensor") {
            Rule& rw = const_cast<Rule&>(r);
            for (auto& sc : rw.sensors) {
                bool satisfied = evaluateSensorCond(sc);
                sc.active = satisfied;
                if (isOr) {
                    if (satisfied) return true;  // OR: достаточно одного
                } else {
                    if (!satisfied) return false; // AND: все должны быть
                }
            }
            return isOr ? false : !r.sensors.empty();
        } 
        else if (r.condType == "button") {
            if (isOr) {
                for (uint8_t pin : r.sourcePins) {
                    if (channels::getButtonState(pin)) return true;
                }
                return false;
            } else {
                for (uint8_t pin : r.sourcePins) {
                    if (!channels::getButtonState(pin)) return false;
                }
                return !r.sourcePins.empty();
            }
        } 
        else if (r.condType == "relay") {
            if (isOr) {
                for (uint8_t pin : r.sourcePins) {
                    if (channels::getRelayState(pin)) return true;
                }
                return false;
            } else {
                for (uint8_t pin : r.sourcePins) {
                    if (!channels::getRelayState(pin)) return false;
                }
                return !r.sourcePins.empty();
            }
        }
        return false;
    }

    inline bool applyRelayStates() {
        bool anyChanged = false;
        for (auto& ch : g_config.channels) {
            if (ch.type != "relay") continue;
            bool shouldBeOn = false;
            bool hasRules = false;
            for (const auto& r : g_config.rules) {
                if (!r.enabled) continue;
                bool refsThis = false;
                for (uint8_t actPin : r.actuators) {
                    if (actPin == ch.pin) { refsThis = true; break; }
                }
                if (!refsThis) continue;
                hasRules = true;
                if (r.active) { shouldBeOn = true; break; }
            }
            if (hasRules) {
                if (channels::setRelay(ch.pin, shouldBeOn)) {
                    anyChanged = true;
                    mqtt::publishRelayState(ch.pin, shouldBeOn);
                }
            }
        }
        return anyChanged;
    }

    // Основной цикл вычисления правил (DAG)
   inline void evaluateRules() {
        // 0. Детектор перехода enabled→disabled: выключить актуаторы
       for (auto& r : g_config.rules) {
            if (r.prevEnabled && !r.enabled) {
                for (uint8_t pin : r.actuators) {
                    if (channels::setRelay(pin, false)) {
                        mqtt::publishRelayState(pin, false);
                    }
                }
            }
            r.prevEnabled = r.enabled;
        }

        // 1. Сбрасываем active у выключенных правил
        for (auto& r : g_config.rules) {
            if (!r.enabled) {
                if (r.active) {
                    r.active = false;
                    mqtt::publishRuleState(r); // <-- Отправляем, что больше не сработало
                }
            }
        }

        // 2. Итеративно разрешаем каскады
        for (int depth = 0; depth < MAX_CASCADE_DEPTH; depth++) {
            bool changed = false;

            for (auto& r : g_config.rules) {
                if (!r.enabled) continue;
                bool newActive = evaluateCondition(r);
                if (newActive != r.active) {
                    r.active = newActive;
                    changed = true;
                    mqtt::publishRuleState(r); // <-- ДОБАВИТЬ: отправка в MQTT при сработке
                }
            }

            applyRelayStates();
            if (!changed) break;
        }
    }
}