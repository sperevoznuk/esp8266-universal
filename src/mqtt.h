#pragma once
#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <vector>
#include <utility>
#include "config.h"
#include "common.h"
#include "channels.h"
#include "sensors.h"
#include "logic.h"

namespace mqtt {

    inline WiFiClient espClient;
    inline PubSubClient client(espClient);

    inline String baseTopic = "";
    inline String deviceId = "";
    inline unsigned long lastReconnectAttempt = 0;
    inline const unsigned long RECONNECT_DELAY_MIN_MS = 5000UL;   // 5 с
    inline const unsigned long RECONNECT_DELAY_MAX_MS = 60000UL;  // 60 с
    inline unsigned long reconnectDelay = RECONNECT_DELAY_MIN_MS;

    // Последние опубликованные значения (id -> значение) — для публикации по изменению
    inline std::vector<std::pair<String, float>> lastPublished;

    // Forward declarations
    inline void syncStates();
    inline void connect();
    inline void sendDiscovery();

    // --- Утилита: publish с ретеншном ---
    inline void pub(const String& topic, const String& payload, bool retain = true) {
        if (client.connected()) {
            // Если это Discovery-топик (для HA) — выводим в лог
            if (topic.startsWith("homeassistant/")) {
                logf("MQTT PUB [%s]: %s", topic.c_str(), payload.c_str());
            }
            bool ok = client.publish(topic.c_str(), payload.c_str(), retain);
            if (!ok && topic.startsWith("homeassistant/")) {
                logf("ОШИБКА: Не удалось отправить Discovery (буфер переполнен?)");
            }
        }
    }

    // --- Публикация состояния реле ---
    inline void publishRelayState(uint8_t pin, bool state) {
        pub(baseTopic + "/relay/" + String(pin) + "/state", state ? "ON" : "OFF");
    }

    // --- Публикация значений всех датчиков и бинарных входов (единый механизм) ---
    // Topic: baseTopic + "/sensor/" + id + "/state"
    // Payload: измерения — число (%.2f); бинарные входы (input=true) — PRESSED/RELEASED.
    inline String formatSensorPayload(const sensors::SensorValue& v) {
        if (v.input) return (v.value > 0.5f) ? "PRESSED" : "RELEASED";
        return fmt2(v.value);
    }

    // Изменилось ли значение относительно последнего опубликованного
    inline bool publishedValueChanged(const sensors::SensorValue& v) {
        for (const auto& lp : lastPublished) {
            if (lp.first == v.id) return fabsf(lp.second - v.value) > 0.001f;
        }
        return true; // ещё не публиковали
    }

    inline void rememberPublished(const sensors::SensorValue& v) {
        for (auto& lp : lastPublished) {
            if (lp.first == v.id) { lp.second = v.value; return; }
        }
        lastPublished.push_back({ v.id, v.value });
    }

    // Публикация значений: force=true — принудительно опубликовать измерения
    // (подключение, периодическая публикация); бинарные входы при этом публикуются
    // только если изменились (или ещё не публиковались).
    // force=false — проход по изменениям: публикуются только изменившиеся бинарные входы
    // (вызывается каждый loop → мгновенная реакция на нажатие).
    inline void publishSensorValues(bool force) {
        for (const auto& v : sensors::values) {
            if (!v.valid) continue;

            bool changed = publishedValueChanged(v);
            if (v.input) {
                if (!changed) continue; // входы — по изменению
            } else {
                if (!force) continue;   // измерения — по периодическому таймеру
            }

            rememberPublished(v);
            pub(baseTopic + "/sensor/" + v.id + "/state", formatSensorPayload(v));
        }
    }
    inline void publishRuleState(const Rule& r) {
        String base = baseTopic + "/rule/" + r.id + "/state";
        
        // Для HA (простые строки)
        pub(base + "/enabled", r.enabled ? "ON" : "OFF");
        pub(base + "/active", r.active ? "ON" : "OFF");
        
        // Оставляем JSON для общего использования (телеметрия / отладка)
        DynamicJsonDocument doc(256);
        doc["enabled"] = r.enabled;
        doc["active"]  = r.active;
        doc["name"]    = r.name;
        String out;
        serializeJson(doc, out);
        pub(base, out);
    }

    inline void publishAllRuleStates() {
        for (const auto& r : g_config.rules) publishRuleState(r);
    }

    // --- Callback на входящие команды ---
    inline void callback(char* topic, byte* payload, unsigned int length) {
        String t(topic);
        String msg;
        for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
        logf("MQTT RX [%s]: %s", topic, msg.c_str());

        // /relay/<pin>/set  (payload: ON / OFF)
        if (t.startsWith(baseTopic + "/relay/")) {
            int start = (baseTopic + "/relay/").length();
            int end = t.indexOf("/", start);
            if (end == -1) return;
            uint8_t pin = t.substring(start, end).toInt();
            bool state = (msg == "ON");
            channels::setRelay(pin, state);
            publishRelayState(pin, state);
            return;
        }

        // /rule/<id>/enabled/set  (payload: 1 / 0)
        if (t.startsWith(baseTopic + "/rule/")) {
            String rest = t.substring((baseTopic + "/rule/").length());
            int idx = rest.indexOf("/");
            if (idx == -1) return;
            String ruleId = rest.substring(0, idx);
            if (rest.endsWith("/enabled/set")) {
                bool enabled = (msg == "1" || msg == "ON" || msg == "true");
                for (auto& r : g_config.rules) {
                    if (r.id == ruleId) {
                        r.enabled = enabled;
                        publishRuleState(r);
                        logf("MQTT: правило '%s' -> %s", r.name.c_str(), enabled ? "ВКЛ" : "ВЫКЛ");
                        break;
                    }
                }
            }
            return;
        }
    }

    // --- Отправка Discovery в Home Assistant ---
    inline void sendDiscovery() {
        String deviceName = g_config.deviceName.length() > 0 ? g_config.deviceName : "ESP8266-Universal";
        String ip = WiFi.localIP().toString();

        // Реле → switch
        for (const auto& ch : g_config.channels) {
            if (ch.type != "relay") continue;
            String topic = "homeassistant/switch/" + deviceId + "_relay" + String(ch.pin) + "/config";
            DynamicJsonDocument doc(512);
            doc["name"] = ch.name.length() ? ch.name : ("Реле D" + String(ch.pin));
            doc["unique_id"] = deviceId + "_relay" + String(ch.pin);
            doc["state_topic"] = baseTopic + "/relay/" + String(ch.pin) + "/state";
            doc["command_topic"] = baseTopic + "/relay/" + String(ch.pin) + "/set";
            doc["payload_on"] = "ON";
            doc["payload_off"] = "OFF";
            
            JsonObject dev = doc.createNestedObject("device");
            JsonArray ids = dev.createNestedArray("identifiers");
            ids.add(deviceId);
            dev["name"] = deviceName;
            dev["model"] = "Universal ESP8266";
            dev["configuration_url"] = "http://" + ip;
            
            String out;
            serializeJson(doc, out);
            pub(topic, out);
        }

        // Датчики и бинарные входы (все типы) → sensor / binary_sensor
        // Единый цикл по реестру датчиков: различие только по признаку v.input.
        // unit/device_class/имя берутся из метаданных SensorValue.
        for (const auto& v : sensors::values) {
            DynamicJsonDocument doc(512);
            doc["name"] = v.name.length() ? v.name : v.id;

            String topic;
            if (v.input) {
                // бинарный вход (кнопка и т.п.) → binary_sensor
                // unique_id/топик совпадают с прежними (_button<pin>) — HA-сущность сохраняется
                topic = "homeassistant/binary_sensor/" + deviceId + "_" + v.kind + String(v.pin) + "/config";
                doc["unique_id"] = deviceId + "_" + v.kind + String(v.pin);
                doc["state_topic"] = baseTopic + "/sensor/" + v.id + "/state";
                doc["payload_on"] = "PRESSED";
                doc["payload_off"] = "RELEASED";
            } else {
                // измерение (temp/hum/co2/...) → sensor
                if (v.unit.length() == 0) continue;
                topic = "homeassistant/sensor/" + deviceId + "_sensor_" + v.id + "/config";
                doc["unique_id"] = deviceId + "_" + (v.kind.length() ? v.kind : String("sensor")) + "_" + v.id;
                doc["state_topic"] = baseTopic + "/sensor/" + v.id + "/state";
                doc["unit_of_measurement"] = v.unit;
                if (v.haClass.length()) doc["device_class"] = v.haClass;
                doc["state_class"] = "measurement";
            }

            JsonObject dev = doc.createNestedObject("device");
            JsonArray ids = dev.createNestedArray("identifiers");
            ids.add(deviceId);
            dev["name"] = deviceName;
            dev["model"] = "Universal ESP8266";
            dev["configuration_url"] = "http://" + ip;

            String out;
            serializeJson(doc, out);
            pub(topic, out);
        }

        // Правила: Switch (вкл/выкл enabled) + Binary Sensor (сработало active)
                // Правила: Switch (вкл/выкл enabled) + Binary Sensor (сработало active)
        for (const auto& r : g_config.rules) {
            String ruleName = r.name.length() ? r.name : ("Правило " + r.id);
            
            // --- Формируем читаемое описание условия ---
            String condDesc = "";
            if (r.condType == "sensor") {
                for (size_t i = 0; i < r.sensors.size(); i++) {
                    if (i > 0) condDesc += (r.combine == "or") ? " ИЛИ " : "; ";
                    const auto& sc = r.sensors[i];
                    String sname = sensors::getNameByRom(sc.rom);
                    if (sname.length() == 0) sname = sc.rom;
                    String op = sc.mode ? "≤" : "≥";
                    String unit = sensors::getUnit(sc.rom);
                    if (unit.length() == 0) unit = (sc.type == "hum") ? "%" : "°C"; // fallback по конфигу
                    condDesc += sname + " " + op + String(sc.target, 1) + unit;
                }
            } else if (r.condType == "button" || r.condType == "relay") {
                String typeLabel = (r.condType == "relay") ? "Реле" : "Кнопка";
                for (size_t i = 0; i < r.sourcePins.size(); i++) {
                    if (i > 0) condDesc += (r.combine == "or") ? " ИЛИ " : "; ";
                    condDesc += typeLabel + " " + String(r.sourcePins[i]);
                }
            }

            // Собираем финальное имя для HA
            String haName = ruleName;
            if (condDesc.length() > 0) {
                haName += " (" + condDesc + ")";
            }

            // 1. Switch (управление)
            String switchTopic = "homeassistant/switch/" + deviceId + "_rule_" + r.id + "/config";
            {
                DynamicJsonDocument doc(768); // Увеличили буфер под длинные имена
                doc["name"] = haName;
                doc["unique_id"] = deviceId + "_rule_" + r.id;
                doc["state_topic"] = baseTopic + "/rule/" + r.id + "/state/enabled";
                doc["command_topic"] = baseTopic + "/rule/" + r.id + "/enabled/set";
                doc["payload_on"] = "ON";
                doc["payload_off"] = "OFF";
                
                JsonObject dev = doc.createNestedObject("device");
                JsonArray ids = dev.createNestedArray("identifiers");
                ids.add(deviceId);
                dev["name"] = deviceName;
                dev["model"] = "Universal ESP8266";
                dev["configuration_url"] = "http://" + ip;
                
                String out;
                serializeJson(doc, out);
                pub(switchTopic, out);
            }

            // 2. Binary Sensor (Сработало)
            String sensorTopic = "homeassistant/binary_sensor/" + deviceId + "_rule_active_" + r.id + "/config";
            {
                DynamicJsonDocument doc(768);
                doc["name"] = haName + " (Сработало)";
                doc["unique_id"] = deviceId + "_rule_active_" + r.id;
                doc["state_topic"] = baseTopic + "/rule/" + r.id + "/state/active";
                doc["payload_on"] = "ON";
                doc["payload_off"] = "OFF";
                doc["device_class"] = "power";
                
                JsonObject dev = doc.createNestedObject("device");
                JsonArray ids = dev.createNestedArray("identifiers");
                ids.add(deviceId);
                dev["name"] = deviceName;
                dev["model"] = "Universal ESP8266";
                dev["configuration_url"] = "http://" + ip;
                
                String out;
                serializeJson(doc, out);
                pub(sensorTopic, out);
            }
        }
    }

    // --- Подключение к брокеру и подписка ---
    inline void connect() {
        if (!g_config.mqttEnabled) return;
        if (g_config.mqttServer.length() == 0) return;
        if (WiFi.status() != WL_CONNECTED) return;

        String clientId = deviceId;
        logf("MQTT: подключение к %s:%d...", g_config.mqttServer.c_str(), g_config.mqttPort);

        String lwtTopic = baseTopic + "/status";
        bool ok;
        if (g_config.mqttUser.length() > 0) {
            ok = client.connect(clientId.c_str(), g_config.mqttUser.c_str(), g_config.mqttPass.c_str(), lwtTopic.c_str(), 1, true, "offline");
        } else {
            ok = client.connect(clientId.c_str(), lwtTopic.c_str(), 1, true, "offline");
        }

        if (!ok) {
            logf("MQTT: ошибка подключения, rc=%d", client.state());
            return;
        }
        logf("MQTT: подключено");

        pub(lwtTopic, "online");
        client.subscribe((baseTopic + "/relay/+/set").c_str());
        client.subscribe((baseTopic + "/rule/+/enabled/set").c_str());

        sendDiscovery();
        publishAllRuleStates();
        for (const auto& ch : g_config.channels) {
            if (ch.type == "relay") publishRelayState(ch.pin, channels::getRelayState(ch.pin));
        }
        lastPublished.clear();          // после подключения публикуем все значения заново
        publishSensorValues(true);      // датчики и бинарные входы (включая кнопки)
    }

    // --- Синхронизация состояний (вызывается из process) ---
    inline void syncStates() {
        // Реле
        static bool lastRelayState[17] = {false};
        for (const auto& ch : g_config.channels) {
            if (ch.type == "relay") {
                bool cur = channels::getRelayState(ch.pin);
                if (cur != lastRelayState[ch.pin]) {
                    lastRelayState[ch.pin] = cur;
                    publishRelayState(ch.pin, cur);
                }
            }
        }
        // Правила
        static String lastRuleActive = "";
        String curHash;
        for (const auto& r : g_config.rules) {
            curHash += r.enabled ? '1' : '0';
            curHash += r.active ? '1' : '0';
        }
        if (curHash != lastRuleActive) {
            lastRuleActive = curHash;
            publishAllRuleStates();
        }
    }
   // Внутри namespace mqtt
    inline void process() {
        if (!g_config.mqttEnabled) return;

        if (!client.connected()) {
            unsigned long now = millis();
            if (now - lastReconnectAttempt >= reconnectDelay) {
                connect();
                // Отсчёт следующей попытки — от КОНЦА текущей (connect() блокирующий)
                lastReconnectAttempt = millis();
                // Экспоненциальный бэкофф: 5 -> 10 -> 20 -> 40 -> 60 с
                reconnectDelay *= 2;
                if (reconnectDelay > RECONNECT_DELAY_MAX_MS) reconnectDelay = RECONNECT_DELAY_MAX_MS;
            }
        } else {
            reconnectDelay = RECONNECT_DELAY_MIN_MS; // связь есть — сбрасываем бэкофф
            client.loop();

            // Изменения бинарных входов (нажатие/отпускание кнопок) — сразу
            publishSensorValues(false);

            // Периодическая публикация всех измерений (период из настроек, по умолчанию 30 с)
            static unsigned long lastTempPub = 0;
            uint16_t tempPeriod = g_config.mqttTempPeriod;
            if (tempPeriod < 1) tempPeriod = 1;
            if (millis() - lastTempPub >= (unsigned long)tempPeriod * 1000UL) {
                lastTempPub = millis();
                publishSensorValues(true);
            }
        }
    }
 
    // --- Запуск MQTT ---
    inline void begin() {
        uint8_t mac[6];
        WiFi.macAddress(mac);
        char suffix[8];
        snprintf(suffix, sizeof(suffix), "%02X%02X%02X", mac[3], mac[4], mac[5]);
        deviceId = String("esp-") + suffix;
        baseTopic = "espuniversal/" + deviceId;

        client.setServer(g_config.mqttServer.c_str(), g_config.mqttPort);
        client.setCallback(callback);
        client.setBufferSize(2048); // Увеличили для Discovery

        if (g_config.mqttEnabled && g_config.mqttServer.length() > 0) {
            logf("MQTT: брокер %s:%d, топик %s", g_config.mqttServer.c_str(), g_config.mqttPort, baseTopic.c_str());
        }
    }

     

} // namespace mqtt