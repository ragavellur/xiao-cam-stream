#include "nvs_storage.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "nvs_storage";
static nvs_handle_t s_nvs_handle = 0;

void nvs_storage_init(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition issue, erasing...");
        nvs_flash_erase();
        nvs_flash_init();
    }
    ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &s_nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS: %s", esp_err_to_name(ret));
    }
}

static bool nvs_write_str(const char *key, const char *value)
{
    return nvs_set_str(s_nvs_handle, key, value) == ESP_OK;
}

static bool nvs_read_str(const char *key, char *value, size_t max_len)
{
    size_t required_size = 0;
    esp_err_t ret = nvs_get_str(s_nvs_handle, key, NULL, &required_size);
    if (ret != ESP_OK || required_size == 0) {
        value[0] = '\0';
        return false;
    }
    if (required_size > max_len) {
        return false;
    }
    return nvs_get_str(s_nvs_handle, key, value, &max_len) == ESP_OK;
}

static void nvs_commit_if_ok(esp_err_t ret)
{
    if (ret == ESP_OK) {
        nvs_commit(s_nvs_handle);
    }
}

bool nvs_save_wifi(const char *ssid, const char *password)
{
    ESP_LOGI(TAG, "Saving WiFi: SSID=%s", ssid);
    esp_err_t ret = ESP_OK;
    ret |= nvs_write_str("wifi_ssid", ssid);
    ret |= nvs_write_str("wifi_pass", password);
    nvs_commit_if_ok(ret);
    return ret == ESP_OK;
}

bool nvs_load_wifi(char *ssid, char *password, size_t len)
{
    bool ok = true;
    ok &= nvs_read_str("wifi_ssid", ssid, len);
    ok &= nvs_read_str("wifi_pass", password, len);
    return ok;
}

bool nvs_has_wifi_config(void)
{
    size_t required_size = 0;
    esp_err_t ret = nvs_get_str(s_nvs_handle, "wifi_ssid", NULL, &required_size);
    return ret == ESP_OK && required_size > 1;
}

bool nvs_save_relay_config(const char *ip, uint16_t port)
{
    ESP_LOGI(TAG, "Saving relay: %s:%d", ip, port);
    esp_err_t ret = ESP_OK;
    ret |= nvs_write_str("relay_ip", ip);
    ret |= nvs_set_u16(s_nvs_handle, "relay_port", port);
    nvs_commit_if_ok(ret);
    return ret == ESP_OK;
}

bool nvs_load_relay_config(char *ip, size_t ip_len, uint16_t *port)
{
    bool ok = true;
    ok &= nvs_read_str("relay_ip", ip, ip_len);
    if (ip[0] == '\0') {
        strncpy(ip, CONFIG_RELAY_SERVER_IP, ip_len);
    }
    ok &= nvs_get_u16(s_nvs_handle, "relay_port", port) == ESP_OK;
    if (*port == 0 || *port == 7000 || *port == 80) {
        *port = CONFIG_RELAY_PUSH_PORT;
    }
    return ok;
}

bool nvs_save_stream_settings(uint16_t resolution, uint8_t quality, const char *title)
{
    ESP_LOGI(TAG, "Saving stream settings");
    esp_err_t ret = ESP_OK;
    ret |= nvs_set_u16(s_nvs_handle, "cam_res", resolution);
    ret |= nvs_set_u8(s_nvs_handle, "cam_qual", quality);
    ret |= nvs_write_str("stream_title", title);
    nvs_commit_if_ok(ret);
    return ret == ESP_OK;
}

bool nvs_load_stream_settings(uint16_t *resolution, uint8_t *quality, char *title, size_t title_len)
{
    nvs_get_u16(s_nvs_handle, "cam_res", resolution);
    nvs_get_u8(s_nvs_handle, "cam_qual", quality);
    nvs_read_str("stream_title", title, title_len);

    if (*resolution == 0) *resolution = CONFIG_CAMERA_FRAME_SIZE;
    if (*quality == 0) *quality = CONFIG_CAMERA_JPEG_QUALITY;
    if (title[0] == '\0') strncpy(title, "ESP32 Live Stream", title_len);
    return true;
}

bool nvs_save_push_endpoint(const streamer_config_t *config)
{
    ESP_LOGI(TAG, "Saving push endpoint: %s", config->wg_endpoint);
    esp_err_t ret = nvs_write_str("wg_endpoint", config->wg_endpoint);
    nvs_commit_if_ok(ret);
    return ret == ESP_OK;
}

bool nvs_load_config(streamer_config_t *config)
{
    memset(config, 0, sizeof(streamer_config_t));
    nvs_load_wifi(config->wifi_ssid, config->wifi_password, NVS_MAX_STR_LEN);
    nvs_load_relay_config(config->relay_ip, sizeof(config->relay_ip), &config->relay_port);
    nvs_load_stream_settings(&config->camera_resolution, &config->camera_quality,
                             config->stream_title, sizeof(config->stream_title));
    nvs_read_str("wg_endpoint", config->wg_endpoint, sizeof(config->wg_endpoint));
    if (config->wg_endpoint[0] == '\0') strcpy(config->wg_endpoint, "16.170.253.170");
    return true;
}

void nvs_clear_all(void)
{
    ESP_LOGW(TAG, "Erasing all NVS data");
    nvs_erase_all(s_nvs_handle);
    nvs_commit(s_nvs_handle);
}
