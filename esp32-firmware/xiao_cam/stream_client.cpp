#include "stream_client.h"
#include <WiFiClient.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

static const char* TAG = "STREAM";

static WiFiClient tcpClient;
static bool connected = false;
static char streamServer[64] = DEFAULT_STREAM_SERVER;
static uint16_t streamPort = DEFAULT_STREAM_PORT;
static char deviceName[32] = "xiaocam";
static char deviceId[STREAM_DEVICE_ID_LEN + 1] = {0};
static bool deviceIdGenerated = false;

static unsigned long lastReconnectAttempt = 0;
static unsigned long reconnectBackoff = 2000;
static const unsigned long MAX_RECONNECT_BACKOFF = 60000;

static void generateDeviceId(char* out, size_t out_len) {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    Preferences prefs;
    prefs.begin(NVS_NAMESPACE, true);
    bool hasId = prefs.getBytes("device_id", out, out_len);
    prefs.end();

    if (!hasId || strlen(out) == 0) {
        snprintf(out, out_len, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

        prefs.begin(NVS_NAMESPACE, false);
        prefs.putBytes("device_id", out, out_len);
        prefs.end();

        ESP_LOGI(TAG, "Generated device ID: %s", out);
    }

    deviceIdGenerated = true;
}

bool streamEnsureDeviceId(char* device_id_out, size_t out_len) {
    if (!deviceIdGenerated) {
        generateDeviceId(deviceId, sizeof(deviceId));
    }
    strncpy(device_id_out, deviceId, out_len);
    return strlen(deviceId) > 0;
}

void streamSetConfig(const char* server, uint16_t port, const char* name) {
    if (server) strncpy(streamServer, server, sizeof(streamServer) - 1);
    if (port > 0) streamPort = port;
    if (name) strncpy(deviceName, name, sizeof(deviceName) - 1);
}

bool streamConnect(const char* server, uint16_t port) {
    if (!deviceIdGenerated) {
        generateDeviceId(deviceId, sizeof(deviceId));
    }

    ESP_LOGI(TAG, "Connecting to %s:%d...", server, port);

    if (!tcpClient.connect(server, port)) {
        ESP_LOGE(TAG, "Failed to connect");
        connected = false;
        return false;
    }
    tcpClient.setTimeout(5000);

    uint8_t handshake[STREAM_MAGIC_LEN + 1 + STREAM_DEVICE_ID_LEN + STREAM_DEVICE_NAME_LEN];
    memset(handshake, 0, sizeof(handshake));

    memcpy(handshake, STREAM_MAGIC, STREAM_MAGIC_LEN);
    handshake[STREAM_MAGIC_LEN] = STREAM_VERSION;
    memcpy(handshake + STREAM_MAGIC_LEN + 1, deviceId, STREAM_DEVICE_ID_LEN);

    size_t nameLen = strlen(deviceName);
    if (nameLen >= STREAM_DEVICE_NAME_LEN) nameLen = STREAM_DEVICE_NAME_LEN - 1;
    memcpy(handshake + STREAM_MAGIC_LEN + 1 + STREAM_DEVICE_ID_LEN, deviceName, nameLen);

    size_t written = tcpClient.write(handshake, sizeof(handshake));
    if (written != sizeof(handshake)) {
        ESP_LOGE(TAG, "Handshake send failed (%d/%d)", written, sizeof(handshake));
        tcpClient.stop();
        connected = false;
        return false;
    }

    unsigned long waitStart = millis();
    while (!tcpClient.available()) {
        if (millis() - waitStart > 5000) {
            ESP_LOGE(TAG, "Handshake response timeout");
            tcpClient.stop();
            connected = false;
            return false;
        }
        delay(10);
    }

    uint8_t response[5];
    int respLen = tcpClient.read(response, sizeof(response));
    if (respLen < 5) {
        ESP_LOGE(TAG, "Invalid handshake response (%d bytes)", respLen);
        tcpClient.stop();
        connected = false;
        return false;
    }

    if (memcmp(response, STREAM_MAGIC, STREAM_MAGIC_LEN) != 0) {
        ESP_LOGE(TAG, "Invalid magic in response");
        tcpClient.stop();
        connected = false;
        return false;
    }

    if (response[4] != 0) {
        ESP_LOGE(TAG, "Server rejected handshake: status=%d", response[4]);
        tcpClient.stop();
        connected = false;
        return false;
    }

    connected = true;
    reconnectBackoff = 2000;
    ESP_LOGI(TAG, "Connected and handshake OK");
    return true;
}

bool streamSendFrame(uint8_t type, const uint8_t* data, size_t len) {
    if (!connected || !tcpClient.connected()) {
        connected = false;
        return false;
    }

    uint32_t timestamp = (uint32_t)(esp_timer_get_time() / 1000000);

    uint8_t header[9];
    header[0] = type;

    header[1] = (timestamp >> 0) & 0xFF;
    header[2] = (timestamp >> 8) & 0xFF;
    header[3] = (timestamp >> 16) & 0xFF;
    header[4] = (timestamp >> 24) & 0xFF;

    header[5] = (len >> 0) & 0xFF;
    header[6] = (len >> 8) & 0xFF;
    header[7] = (len >> 16) & 0xFF;
    header[8] = (len >> 24) & 0xFF;

    size_t headerWritten = tcpClient.write(header, sizeof(header));
    if (headerWritten != sizeof(header)) {
        ESP_LOGE(TAG, "Failed to send packet header");
        connected = false;
        return false;
    }

    size_t payloadWritten = tcpClient.write(data, len);
    if (payloadWritten != len) {
        ESP_LOGE(TAG, "Failed to send payload (%d/%d)", payloadWritten, len);
        connected = false;
        return false;
    }

    return true;
}

void streamDisconnect() {
    if (tcpClient.connected()) {
        tcpClient.stop();
    }
    connected = false;
    ESP_LOGI(TAG, "Disconnected");
}

bool streamIsConnected() {
    if (connected && !tcpClient.connected()) {
        connected = false;
    }
    return connected;
}

void streamReconnect() {
    unsigned long now = millis();
    if (now - lastReconnectAttempt < reconnectBackoff) {
        return;
    }
    lastReconnectAttempt = now;

    ESP_LOGI(TAG, "Attempting reconnect to %s:%d (backoff=%lu ms)", streamServer, streamPort, reconnectBackoff);

    tcpClient.stop();
    connected = false;

    if (tcpClient.connect(streamServer, streamPort)) {
        ESP_LOGI(TAG, "TCP connected, performing handshake...");
        connected = true;

        tcpClient.setTimeout(5000);

        uint8_t handshake[STREAM_MAGIC_LEN + 1 + STREAM_DEVICE_ID_LEN + STREAM_DEVICE_NAME_LEN];
        memset(handshake, 0, sizeof(handshake));

        memcpy(handshake, STREAM_MAGIC, STREAM_MAGIC_LEN);
        handshake[STREAM_MAGIC_LEN] = STREAM_VERSION;
        memcpy(handshake + STREAM_MAGIC_LEN + 1, deviceId, STREAM_DEVICE_ID_LEN);

        size_t nameLen = strlen(deviceName);
        if (nameLen >= STREAM_DEVICE_NAME_LEN) nameLen = STREAM_DEVICE_NAME_LEN - 1;
        memcpy(handshake + STREAM_MAGIC_LEN + 1 + STREAM_DEVICE_ID_LEN, deviceName, nameLen);

        if (tcpClient.write(handshake, sizeof(handshake)) != sizeof(handshake)) {
            ESP_LOGE(TAG, "Reconnect handshake send failed");
            connected = false;
            reconnectBackoff = min(reconnectBackoff * 2, MAX_RECONNECT_BACKOFF);
            return;
        }

        unsigned long waitStart = millis();
        while (!tcpClient.available()) {
            if (millis() - waitStart > 5000) {
                ESP_LOGE(TAG, "Reconnect handshake timeout");
                connected = false;
                reconnectBackoff = min(reconnectBackoff * 2, MAX_RECONNECT_BACKOFF);
                return;
            }
            delay(10);
        }

        uint8_t response[5];
        int respLen = tcpClient.read(response, sizeof(response));
        if (respLen >= 5 && memcmp(response, STREAM_MAGIC, STREAM_MAGIC_LEN) == 0 && response[4] == 0) {
            connected = true;
            reconnectBackoff = 2000;
            ESP_LOGI(TAG, "Reconnected successfully");
        } else {
            connected = false;
            reconnectBackoff = min(reconnectBackoff * 2, MAX_RECONNECT_BACKOFF);
            ESP_LOGE(TAG, "Reconnect handshake failed");
        }
    } else {
        connected = false;
        reconnectBackoff = min(reconnectBackoff * 2, MAX_RECONNECT_BACKOFF);
        ESP_LOGE(TAG, "Reconnect TCP failed");
    }
}
