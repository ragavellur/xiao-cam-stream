#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs_storage.h"
#include "wifi_manager.h"
#include "camera_stream.h"
#include "audio_stream.h"
#include "web_server.h"

static const char *TAG = "main";
static streamer_config_t s_config;
static httpd_handle_t s_web_server = NULL;

static void start_streaming(void)
{
    ESP_LOGI(TAG, "Streaming mode: MJPEG pull + audio (no push)");
}

bool main_is_streaming(void) { return camera_stream_push_is_active(); }

static void on_wifi(wifi_state_t state)
{
    if (state == WIFI_STATE_CONNECTED)
        ESP_LOGI(TAG, "WiFi: %s", wifi_manager_get_ip());
}

static void setup(void)
{
    if (!camera_stream_init(s_config.camera_resolution, s_config.camera_quality)) {
        ESP_LOGE(TAG, "Camera failed");
        return;
    }
    if (!audio_stream_init()) {
        ESP_LOGW(TAG, "Audio init failed, continuing without audio");
    }
    web_server_init(&s_config);
    s_web_server = web_server_start();
    camera_stream_start(s_web_server);
    audio_stream_start(s_web_server);
    start_streaming();
    ESP_LOGI(TAG, "Ready at http://%s/", wifi_manager_get_ip());
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== ESP32S3 CAMERA + AUDIO ===");
    nvs_storage_init();
    nvs_load_config(&s_config);
    wifi_manager_init(on_wifi);
    if (s_config.wifi_ssid[0]) {
        if (!wifi_manager_start_sta(s_config.wifi_ssid, s_config.wifi_password)) {
            ESP_LOGW(TAG, "STA failed, starting AP for provisioning");
            wifi_manager_start_ap(CONFIG_WIFI_AP_SSID, NULL);
        }
    } else {
        wifi_manager_start_ap(CONFIG_WIFI_AP_SSID, NULL);
    }
    setup();
    while (1) vTaskDelay(pdMS_TO_TICKS(60000));
}
