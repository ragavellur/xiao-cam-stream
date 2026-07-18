#include "wifi_manager.h"
#include "esp_log.h"
#include <Arduino.h>

static const char* TAG = "WIFI";
static DNSServer dnsServer;
static bool apModeActive = false;
static bool scanning = false;
static String scanResultsJson = "";

void wifiStartAP() {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(DEFAULT_AP_SSID, DEFAULT_AP_PASS, AP_CHANNEL, 0, AP_MAX_CONNECTIONS);

    IPAddress apIP;
    apIP.fromString(DEFAULT_AP_IP);
    WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));

    dnsServer.start(53, "*", apIP);

    apModeActive = true;
    ESP_LOGI(TAG, "AP started: %s, IP: %s", DEFAULT_AP_SSID, WiFi.softAPIP().toString().c_str());
}

void wifiStopAP() {
    if (apModeActive) {
        dnsServer.stop();
        WiFi.softAPdisconnect(true);
        apModeActive = false;
        ESP_LOGI(TAG, "AP stopped");
    }
}

void wifiHandleDNS() {
    if (apModeActive) {
        dnsServer.processNextRequest();
    }
}

void wifiStartScan() {
    scanning = true;
    scanResultsJson = "";

    WiFi.scanDelete();
    int n = WiFi.scanNetworks(false, true);
    ESP_LOGI(TAG, "Found %d networks", n);

    scanResultsJson = "[";
    for (int i = 0; i < n; i++) {
        if (i > 0) scanResultsJson += ",";
        scanResultsJson += "{";
        scanResultsJson += "\"ssid\":\"" + WiFi.SSID(i) + "\",";
        scanResultsJson += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
        scanResultsJson += "\"enc\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? 1 : 0);
        scanResultsJson += "}";
    }
    scanResultsJson += "]";
    scanning = false;
}

String wifiGetScanResults() {
    return scanResultsJson;
}

bool wifiConnectSTA(const char* ssid, const char* pass) {
    ESP_LOGI(TAG, "Connecting to %s...", ssid);

    if (apModeActive) {
        dnsServer.stop();
        apModeActive = false;
    }

    WiFi.disconnect();
    delay(100);
    WiFi.mode(WIFI_STA);

    if (strlen(pass) == 0) {
        WiFi.begin(ssid);
    } else {
        WiFi.begin(ssid, pass);
    }

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > WIFI_CONNECT_TIMEOUT_MS) {
            ESP_LOGE(TAG, "Connection timeout");
            WiFi.disconnect();
            return false;
        }
        delay(500);
        ESP_LOGD(TAG, "Connecting... status=%d", WiFi.status());
    }

    ESP_LOGI(TAG, "Connected! IP: %s", WiFi.localIP().toString().c_str());
    return true;
}

void wifiDisconnect() {
    WiFi.disconnect(true);
    ESP_LOGI(TAG, "WiFi disconnected");
}

bool wifiIsConnected() {
    return WiFi.status() == WL_CONNECTED;
}

IPAddress wifiGetIP() {
    if (apModeActive) {
        return WiFi.softAPIP();
    }
    return WiFi.localIP();
}
