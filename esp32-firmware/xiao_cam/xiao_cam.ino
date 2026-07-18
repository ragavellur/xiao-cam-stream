#include "config.h"
#include "camera_handler.h"
#include "audio_handler.h"
#include "wifi_manager.h"
#include "stream_client.h"
#include "stream_pipeline.h"
#include "config_manager.h"
#include "web_server.h"

#include <Arduino.h>
#include <WiFi.h>
#include "esp_log.h"
#include "esp_timer.h"

static const char* TAG = "MAIN";

static DeviceConfig deviceConfig;
static volatile bool streamActive = false;
static TaskHandle_t captureTaskHandle = NULL;
static TaskHandle_t sendTaskHandle = NULL;

static void captureTask(void* param) {
    ESP_LOGI(TAG, "Capture task started on core %d", xPortGetCoreID());

    while (streamActive) {
        camera_fb_t* fb = cameraCapture();
        if (fb) {
            uint32_t ts = (uint32_t)(esp_timer_get_time() / 1000000);
            pipelinePush(PKT_TYPE_VIDEO, fb->buf, fb->len, ts);
            esp_camera_fb_return(fb);
        }

        size_t audioBytes = 0;
        int16_t* audio = audioCapture(&audioBytes);
        if (audio && audioBytes > 0) {
            uint32_t ts = (uint32_t)(esp_timer_get_time() / 1000000);
            pipelinePush(PKT_TYPE_AUDIO, (uint8_t*)audio, audioBytes, ts);
            free(audio);
        }

        vTaskDelay(pdMS_TO_TICKS(1000 / deviceConfig.fps_target));
    }

    ESP_LOGI(TAG, "Capture task exiting");
    captureTaskHandle = NULL;
    vTaskDelete(NULL);
}

static void sendTask(void* param) {
    ESP_LOGI(TAG, "Send task started on core %d", xPortGetCoreID());

    while (streamActive) {
        if (!streamIsConnected()) {
            ESP_LOGI(TAG, "Send: reconnecting to %s:%d...",
                     deviceConfig.stream_server, deviceConfig.stream_port);
            streamReconnect();
            if (!streamIsConnected()) {
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            ESP_LOGI(TAG, "Send: reconnected");
        }

        QueuedFrame frame = pipelinePop(pdMS_TO_TICKS(500));
        if (frame.data) {
            if (!streamSendFrame(frame.type, frame.data, frame.len)) {
                ESP_LOGW(TAG, "Send: frame send failed");
            }
            pipelineFree(&frame);
        }
    }

    ESP_LOGI(TAG, "Send task exiting");
    sendTaskHandle = NULL;
    vTaskDelete(NULL);
}

static bool startStream() {
    if (streamActive) return true;

    streamSetConfig(deviceConfig.stream_server, deviceConfig.stream_port, deviceConfig.device_name);

    if (!pipelineInit(STREAM_QUEUE_DEPTH)) {
        ESP_LOGE(TAG, "Pipeline init failed");
        return false;
    }

    if (!streamIsConnected()) {
        ESP_LOGI(TAG, "Connecting to stream server %s:%d...",
                 deviceConfig.stream_server, deviceConfig.stream_port);
        if (!streamConnect(deviceConfig.stream_server, deviceConfig.stream_port)) {
            ESP_LOGW(TAG, "Initial connection failed, will retry in background");
        }
    }

    streamActive = true;

    xTaskCreatePinnedToCore(captureTask, "capture", TASK_STACK_CAPTURE,
                            NULL, TASK_CAPTURE_PRIORITY, &captureTaskHandle, STREAM_CORE_CAPTURE);
    xTaskCreatePinnedToCore(sendTask, "sender", TASK_STACK_SEND,
                            NULL, TASK_SEND_PRIORITY, &sendTaskHandle, STREAM_CORE_SEND);

    digitalWrite(BUILTIN_LED, HIGH);
    ESP_LOGI(TAG, "Stream started (capture=Core%d, send=Core%d)", STREAM_CORE_CAPTURE, STREAM_CORE_SEND);
    return true;
}

static void stopStream() {
    if (!streamActive) return;

    ESP_LOGI(TAG, "Stopping stream...");
    streamActive = false;

    vTaskDelay(pdMS_TO_TICKS(500));

    if (captureTaskHandle) {
        vTaskDelete(captureTaskHandle);
        captureTaskHandle = NULL;
    }
    if (sendTaskHandle) {
        vTaskDelete(sendTaskHandle);
        sendTaskHandle = NULL;
    }

    pipelineFlush();
    streamDisconnect();
    pipelineDestroy();

    digitalWrite(BUILTIN_LED, LOW);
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

        ESP_LOGI(TAG, "AP mode: connect to %s and visit %s", DEFAULT_AP_SSID, DEFAULT_AP_IP);
        while (true) {
            wifiHandleDNS();
            webServerHandleClient();
            delay(10);
        }
    }

    ESP_LOGI(TAG, "Valid config, connecting to WiFi: %s", deviceConfig.wifi_ssid);
    digitalWrite(BUILTIN_LED, LOW);

    if (!wifiConnectSTA(deviceConfig.wifi_ssid, deviceConfig.wifi_pass)) {
        ESP_LOGW(TAG, "WiFi failed, falling back to AP mode");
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

    ESP_LOGI(TAG, "Initializing audio...");
    if (!audioInit()) {
        ESP_LOGW(TAG, "Audio init failed, continuing without audio");
    }

    cameraSetResolution((framesize_t)deviceConfig.camera_res);

    ESP_LOGI(TAG, "Ready. Visit %s to start stream.", WiFi.localIP().toString().c_str());
}

void loop() {
    webServerHandleClient();

    static unsigned long lastStatusPrint = 0;
    if (millis() - lastStatusPrint > 30000) {
        ESP_LOGI(TAG, "Status: IP=%s WiFi=%s Stream=%s Heap=%d Uptime=%lus",
                 WiFi.localIP().toString().c_str(),
                 wifiIsConnected() ? "OK" : "DOWN",
                 streamIsConnected() ? "LIVE" : "IDLE",
                 ESP.getFreeHeap(),
                 millis() / 1000);
        lastStatusPrint = millis();
    }

    delay(10);
}
