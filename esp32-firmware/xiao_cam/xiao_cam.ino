#include "config.h"
#include "camera_handler.h"
#include "stream_client.h"
#include "stream_pipeline.h"

#include <Arduino.h>
#include <WiFi.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_psram.h"

static const char* TAG = "MAIN";

static const char* WIFI_SSID = "RagaNet";
static const char* WIFI_PASS = "sarasuaaar";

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
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    ESP_LOGI(TAG, "Capture task exiting");
    captureTaskHandle = NULL;
    vTaskDelete(NULL);
}

static void sendTask(void* param) {
    ESP_LOGI(TAG, "Send task started on core %d", xPortGetCoreID());

    while (streamActive) {
        if (!streamIsConnected()) {
            ESP_LOGI(TAG, "Send: connecting to %s:%d...",
                     DEFAULT_STREAM_SERVER, DEFAULT_STREAM_PORT);
            streamReconnect();
            if (!streamIsConnected()) {
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            ESP_LOGI(TAG, "Send: connected");
        }

        QueuedFrame frame = pipelinePop(pdMS_TO_TICKS(500));
        if (frame.data) {
            if (!streamSendFrame(frame.type, frame.data, frame.len)) {
                ESP_LOGW(TAG, "Send: frame send failed");
            } else {
                ESP_LOGD(TAG, "Send: sent %d bytes type=%d", frame.len, frame.type);
            }
            pipelineFree(&frame);
        }
    }

    ESP_LOGI(TAG, "Send task exiting");
    sendTaskHandle = NULL;
    vTaskDelete(NULL);
}

void setup() {
    Serial.begin(115200);
    delay(2000);

    Serial.println("=== XIAO Step 2: WiFi + Video Stream ===");
    Serial.printf("Free heap: %d bytes\n", ESP.getFreeHeap());
    Serial.printf("PSRAM: %d KB\n", ESP.getFreePsram() / 1024);

    pinMode(BUILTIN_LED, OUTPUT);
    digitalWrite(BUILTIN_LED, LOW);

    Serial.println("Initializing camera...");
    if (!cameraInit()) {
        Serial.println("FATAL: Camera init failed!");
        while (true) delay(1000);
    }
    Serial.println("Camera OK");

    Serial.printf("Connecting to WiFi: %s\n", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 15000) {
            Serial.println("WiFi timeout!");
            while (true) delay(1000);
        }
        delay(500);
        Serial.print(".");
    }
    Serial.printf("\nWiFi OK, IP: %s RSSI: %d\n",
                   WiFi.localIP().toString().c_str(), WiFi.RSSI());
    WiFi.setSleep(false);

    streamSetConfig(DEFAULT_STREAM_SERVER, DEFAULT_STREAM_PORT, "xiaocam");

    if (!pipelineInit(STREAM_QUEUE_DEPTH)) {
        Serial.println("FATAL: Pipeline init failed!");
        while (true) delay(1000);
    }

    if (!streamConnect(DEFAULT_STREAM_SERVER, DEFAULT_STREAM_PORT)) {
        Serial.println("WARN: Initial connect failed, will retry");
    } else {
        Serial.println("Stream server connected!");
    }

    streamActive = true;

    xTaskCreatePinnedToCore(captureTask, "capture", TASK_STACK_CAPTURE,
                            NULL, TASK_CAPTURE_PRIORITY, &captureTaskHandle, STREAM_CORE_CAPTURE);
    xTaskCreatePinnedToCore(sendTask, "sender", TASK_STACK_SEND,
                            NULL, TASK_SEND_PRIORITY, &sendTaskHandle, STREAM_CORE_SEND);

    digitalWrite(BUILTIN_LED, HIGH);
    Serial.println("=== Streaming started ===");
}

void loop() {
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint > 10000) {
        Serial.printf("WiFi=%s Stream=%s Heap=%d PSRAM=%dKB Uptime=%lus\n",
                       WiFi.status() == WL_CONNECTED ? "OK" : "DOWN",
                       streamIsConnected() ? "LIVE" : "IDLE",
                       ESP.getFreeHeap(),
                       ESP.getFreePsram() / 1024,
                       millis() / 1000);
        lastPrint = millis();
    }
    delay(100);
}
