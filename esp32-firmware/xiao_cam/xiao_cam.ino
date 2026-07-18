#include "config.h"
#include "camera_handler.h"
#include "audio_handler.h"
#include "wifi_manager.h"
#include "stream_client.h"
#include "config_manager.h"
#include "web_server.h"

#include <Arduino.h>
#include <WiFi.h>
#include "esp_log.h"
#include "esp_timer.h"

static const char* TAG = "MAIN";

static DeviceConfig deviceConfig;
static volatile bool streamRunning = false;
static TaskHandle_t streamTaskHandle = NULL;
static unsigned long streamStartTime = 0;
static bool streamAutoStart = true;

static void streamTask(void* param) {
    ESP_LOGI(TAG, "Stream task started on core %d", xPortGetCoreID());

    streamSetConfig(deviceConfig.stream_server, deviceConfig.stream_port, deviceConfig.device_name);
    streamStartTime = millis();

    while (true) {
        if (streamIsConnected()) {
            camera_fb_t* fb = cameraCapture();
            if (fb) {
                if (!streamSendFrame(PKT_TYPE_VIDEO, fb->buf, fb->len)) {
                    ESP_LOGW(TAG, "Video send failed");
                }
                esp_camera_fb_return(fb);
            }

            size_t audioBytes = 0;
            int16_t* audio = audioCapture(&audioBytes);
            if (audio && audioBytes > 0) {
                if (!streamSendFrame(PKT_TYPE_AUDIO, (uint8_t*)audio, audioBytes)) {
                    ESP_LOGW(TAG, "Audio send failed");
                }
                free(audio);
            }

            unsigned long frameDelay = 1000 / deviceConfig.fps_target;
            unsigned long captureTime = millis() - streamStartTime;
            if (captureTime < frameDelay) {
                delay(frameDelay - captureTime);
            }
            streamStartTime = millis();
        } else {
            ESP_LOGI(TAG, "Stream disconnected, attempting reconnect...");
            streamReconnect();
            delay(5000);
        }
    }
}

static void startStreamTask() {
    if (streamTaskHandle != NULL) return;

    streamRunning = true;
    xTaskCreatePinnedToCore(
        streamTask,
        "stream",
        8192,
        NULL,
        5,
        &streamTaskHandle,
        1
    );

    ESP_LOGI(TAG, "Stream task created on Core 1");
}

static void stopStreamTask() {
    if (streamTaskHandle != NULL) {
        vTaskDelete(streamTaskHandle);
        streamTaskHandle = NULL;
    }
    streamRunning = false;
    streamDisconnect();
}

static bool startStream() {
    if (streamRunning) return true;
    if (!streamIsConnected()) {
        ESP_LOGI(TAG, "Connecting to stream server...");
        if (!streamConnect(deviceConfig.stream_server, deviceConfig.stream_port)) {
            ESP_LOGW(TAG, "Stream connection failed");
            return false;
        }
    }
    streamRunning = true;
    startStreamTask();
    return true;
}

static void stopStream() {
    stopStreamTask();
    ESP_LOGI(TAG, "Stream stopped");
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    ESP_LOGI(TAG, "=== XIAO ESP32S3 Sense Camera ===");
    ESP_LOGI(TAG, "Free heap: %d bytes", ESP.getFreeHeap());

    pinMode(BUILTIN_LED, OUTPUT);
    digitalWrite(BUILTIN_LED, LOW);

    configLoad(&deviceConfig);

    if (!configIsValid()) {
        ESP_LOGI(TAG, "No valid config, entering AP setup mode");

        digitalWrite(BUILTIN_LED, HIGH);

        wifiStartAP();

        webServerStart(&deviceConfig, startStream, stopStream);

        ESP_LOGI(TAG, "AP mode active. Connect to %s and visit %s", DEFAULT_AP_SSID, DEFAULT_AP_IP);

        while (true) {
            wifiHandleDNS();
            webServerHandleClient();
            delay(10);
        }
    }

    ESP_LOGI(TAG, "Valid config found, starting in STA mode");
    ESP_LOGI(TAG, "Connecting to WiFi: %s", deviceConfig.wifi_ssid);

    digitalWrite(BUILTIN_LED, LOW);

    if (!wifiConnectSTA(deviceConfig.wifi_ssid, deviceConfig.wifi_pass)) {
        ESP_LOGW(TAG, "WiFi connection failed, falling back to AP mode");
        digitalWrite(BUILTIN_LED, HIGH);
        wifiStartAP();
        webServerStart(&deviceConfig, startStream, stopStream);
        while (true) {
            wifiHandleDNS();
            webServerHandleClient();
            delay(10);
        }
    }

    digitalWrite(BUILTIN_LED, LOW);
    ESP_LOGI(TAG, "WiFi connected. IP: %s", WiFi.localIP().toString().c_str());

    webServerStart(&deviceConfig, startStream, stopStream);

    ESP_LOGI(TAG, "Initializing camera...");
    if (!cameraInit()) {
        ESP_LOGE(TAG, "Camera init failed! Restarting...");
        delay(2000);
        ESP.restart();
    }

    ESP_LOGI(TAG, "Camera initialized successfully");

    ESP_LOGI(TAG, "Initializing audio...");
    if (!audioInit()) {
        ESP_LOGW(TAG, "Audio init failed, continuing without audio");
    } else {
        ESP_LOGI(TAG, "Audio initialized successfully");
    }

    cameraSetResolution((framesize_t)deviceConfig.camera_res);

    ESP_LOGI(TAG, "Stream server configured: %s:%d (manual start via web UI)", deviceConfig.stream_server, deviceConfig.stream_port);

    ESP_LOGI(TAG, "System ready. Visit device IP to configure stream.");
}

void loop() {
    webServerHandleClient();

    static unsigned long lastStatusPrint = 0;
    if (millis() - lastStatusPrint > 30000) {
        ESP_LOGI(TAG, "Status: IP=%s, WiFi=%s, Stream=%s, Heap=%d, Uptime=%lus",
                 WiFi.localIP().toString().c_str(),
                 wifiIsConnected() ? "OK" : "DISCONNECTED",
                 streamIsConnected() ? "CONNECTED" : "DISCONNECTED",
                 ESP.getFreeHeap(),
                 millis() / 1000);
        lastStatusPrint = millis();
    }

    delay(10);
}
