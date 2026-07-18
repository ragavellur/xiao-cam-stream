#include "camera_handler.h"
#include "esp_camera.h"
#include "esp_log.h"
#include <Arduino.h>

static const char* TAG = "CAM";
static bool cameraInitialized = false;

bool cameraInit() {
    camera_config_t config;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_PIN;
    config.pin_d1 = Y3_PIN;
    config.pin_d2 = Y4_PIN;
    config.pin_d3 = Y5_PIN;
    config.pin_d4 = Y6_PIN;
    config.pin_d5 = Y7_PIN;
    config.pin_d6 = Y8_PIN;
    config.pin_d7 = Y9_PIN;
    config.pin_xclk = XCLK_PIN;
    config.pin_pclk = PCLK_PIN;
    config.pin_vsync = VSYNC_PIN;
    config.pin_href = HREF_PIN;
    config.pin_sccb_sda = SIOD_PIN;
    config.pin_sccb_scl = SIOC_PIN;
    config.pin_pwdn = PWDN_PIN;
    config.pin_reset = RESET_PIN;
    config.xclk_freq_hz = DEFAULT_XCLK_FREQ;
    config.pixel_format = PIXFORMAT_JPEG;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.jpeg_quality = DEFAULT_JPEG_QUALITY;
    config.fb_count = 2;

    if (psramFound()) {
        config.frame_size = FRAMESIZE_VGA;
        config.fb_count = 2;
        ESP_LOGI(TAG, "PSRAM found, using VGA with double buffer");
    } else {
        config.frame_size = FRAMESIZE_QQVGA;
        config.jpeg_quality = 14;
        config.fb_count = 1;
        ESP_LOGW(TAG, "No PSRAM, reducing to QQVGA");
    }

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Camera init failed with error 0x%x", err);
        cameraInitialized = false;
        return false;
    }

    sensor_t *s = esp_camera_sensor_get();
    if (s) {
        s->set_brightness(s, 1);
        s->set_saturation(s, 0);
        s->set_vflip(s, 0);
        s->set_hmirror(s, 0);
        s->set_framesize(s, config.frame_size);
        s->set_quality(s, DEFAULT_JPEG_QUALITY);
    }

    cameraInitialized = true;
    ESP_LOGI(TAG, "Camera initialized successfully");
    return true;
}

camera_fb_t* cameraCapture() {
    if (!cameraInitialized) {
        ESP_LOGE(TAG, "Camera not initialized");
        return NULL;
    }

    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
        ESP_LOGE(TAG, "Failed to capture frame");
        return NULL;
    }

    return fb;
}

void cameraSetResolution(framesize_t res) {
    if (!cameraInitialized) return;

    sensor_t *s = esp_camera_sensor_get();
    if (s) {
        s->set_framesize(s, res);
        ESP_LOGI(TAG, "Resolution set to %d", res);
    }
}

bool cameraIsInitialized() {
    return cameraInitialized;
}
