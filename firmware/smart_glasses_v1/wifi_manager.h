#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <WiFi.h>
#include "config.h"

// =====================================================================
//  GESTORE WI-FI: Connessione, Monitoraggio e Riconnessione Automatica
// =====================================================================

inline void setWiFiPowerSave(bool enable) {
    WiFi.setSleep(enable);
}

bool initWiFi(const AppConfig& config, int timeoutMs = 15000) {
    if (config.wifi_ssid.length() == 0 || config.wifi_ssid == "NomeDellaRete") {
        Serial.println("[WIFI] ERRORE: SSID non configurato in settings.txt!");
        return false;
    }

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false); // Massima reattività durante l'handshake iniziale
    WiFi.begin(config.wifi_ssid.c_str(), config.wifi_pass.c_str());

    Serial.printf("[WIFI] Connessione a '%s'", config.wifi_ssid.c_str());
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - start < (unsigned long)timeoutMs)) {
        delay(300);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[WIFI] Connesso! IP: %s | RSSI: %d dBm\n",
                      WiFi.localIP().toString().c_str(), WiFi.RSSI());
        WiFi.setSleep(true); // Attiva Modem-Sleep a riposo per ridurre il calore dell'ESP32
        return true;
    }

    Serial.println("[WIFI] ERRORE: Timeout connessione Wi-Fi!");
    return false;
}

// Verifica che il Wi-Fi sia attivo prima di una chiamata API; se caduto, tenta riconnessione
bool ensureWiFiConnected(const AppConfig& config) {
    if (WiFi.status() == WL_CONNECTED) return true;
    Serial.println("[WIFI] Connessione persa. Riconnessione in corso...");
    return initWiFi(config, 10000);
}

#endif
