#pragma once
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include "config.h"
#include "common.h"

namespace wifiSetup {

    inline ESP8266WebServer* mainServer = nullptr;

    inline bool isConfigMode = false;
    inline bool wifiReady = false;
    inline String apName;

    inline unsigned long disconnectStartTime = 0;
    inline unsigned long lastWifiCheck = 0;

    inline void startAP() {
        if (isConfigMode) return;
        isConfigMode = true;
        disconnectStartTime = 0;
        logf("Запуск AP: %s", apName.c_str());

        WiFi.mode(WIFI_AP_STA);
        WiFi.softAP(apName.c_str());
        IPAddress apIP = WiFi.softAPIP();
        logf("AP IP: %s (открытая сеть). Заходите на веб-интерфейс.", apIP.toString().c_str());
    }

    inline void begin(ESP8266WebServer* server) {
        mainServer = server;

        // Формируем имя точки доступа
        uint8_t mac[6];
        WiFi.macAddress(mac);
        char suffix[8];
        snprintf(suffix, sizeof(suffix), "%02X%02X%02X", mac[3], mac[4], mac[5]);
        apName = String(AP_NAME_PREFIX) + "-" + suffix;

        // Настройки для стабильности
        WiFi.persistent(true);
        WiFi.setSleepMode(WIFI_NONE_SLEEP);
        WiFi.mode(WIFI_STA);

        logf("Попытка подключения к сохраненной сети...");
        WiFi.begin();

        unsigned long startAttemptTime = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 15000) {
            delay(500);
            Serial.print(".");
        }
        Serial.println();

        if (WiFi.status() == WL_CONNECTED) {
            wifiReady = true;
            logf("Wi-Fi OK. SSID=%s  IP=%s", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
        } else {
            disconnectStartTime = millis();
            String savedSSID = WiFi.SSID();
            if (savedSSID.length() == 0) {
                logf("Нет сохраненной сети. Запуск AP...");
                startAP();
            } else {
                logf("Не удалось подключиться к %s. Ждем...", savedSSID.c_str());
            }
        }
    }

    inline void tick() {
        // Если мы в режиме AP, проверяем — не подключились ли в фоне к роутеру
        if (isConfigMode) {
            if (WiFi.status() == WL_CONNECTED) {
                logf("Wi-Fi подключен в фоне! IP=%s. Отключаем AP.", WiFi.localIP().toString().c_str());
                WiFi.mode(WIFI_STA);
                isConfigMode = false;
                wifiReady = true;
            }
        }
        // Если мы не в сети и не в режиме настройки
        else if (!wifiReady) {
            if (millis() - lastWifiCheck >= WIFI_CHECK_INTERVAL_MS) {
                lastWifiCheck = millis();
                logf("Попытка реконнекта...");
                WiFi.reconnect();
            }
            if (WiFi.status() == WL_CONNECTED) {
                wifiReady = true;
                logf("Wi-Fi восстановлен. IP=%s", WiFi.localIP().toString().c_str());
            }
            // Таймаут на поднятие AP (без портала, просто точка доступа)
            if (disconnectStartTime > 0 && (millis() - disconnectStartTime >= PORTAL_START_TIMEOUT_MS)) {
                startAP();
            }
        }
    }

} // namespace wifiSetup
