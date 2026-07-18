#pragma once

#include <stdbool.h>
#include <stdint.h>

#define NVS_NAMESPACE "streamer"
#define NVS_MAX_STR_LEN 128

typedef struct {
    char wifi_ssid[NVS_MAX_STR_LEN];
    char wifi_password[NVS_MAX_STR_LEN];
    char relay_ip[64];
    uint16_t relay_port;
    uint16_t camera_resolution;
    uint8_t camera_quality;
    char stream_title[128];
    char wg_endpoint[64];
} streamer_config_t;

void nvs_storage_init(void);
bool nvs_load_config(streamer_config_t *config);
bool nvs_save_wifi(const char *ssid, const char *password);
bool nvs_load_wifi(char *ssid, char *password, size_t len);
bool nvs_has_wifi_config(void);
bool nvs_save_relay_config(const char *ip, uint16_t port);
bool nvs_load_relay_config(char *ip, size_t ip_len, uint16_t *port);
bool nvs_save_stream_settings(uint16_t resolution, uint8_t quality, const char *title);
bool nvs_load_stream_settings(uint16_t *resolution, uint8_t *quality, char *title, size_t title_len);
bool nvs_save_push_endpoint(const streamer_config_t *config);
void nvs_clear_all(void);
