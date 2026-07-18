#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "esp_wifi_types.h"

typedef enum {
    WIFI_STATE_DISCONNECTED = 0,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECTED,
    WIFI_STATE_AP_MODE,
    WIFI_STATE_AP_STA_MODE,
} wifi_state_t;

typedef void (*wifi_state_cb_t)(wifi_state_t state);

void wifi_manager_init(wifi_state_cb_t state_callback);
bool wifi_manager_start_ap(const char *ssid, const char *password);
bool wifi_manager_start_sta(const char *ssid, const char *password);
bool wifi_manager_start_ap_sta(const char *ap_ssid, const char *ap_pass,
                               const char *sta_ssid, const char *sta_pass);
wifi_state_t wifi_manager_get_state(void);
bool wifi_manager_is_connected(void);
char *wifi_manager_get_ip(void);
char *wifi_manager_get_ap_ip(void);
int wifi_manager_get_rssi(void);
bool wifi_manager_check_internet(void);
void wifi_manager_start_scan(void);
bool wifi_manager_is_scanning(void);
bool wifi_manager_is_scan_done(void);
esp_err_t wifi_manager_get_scan_results(wifi_ap_record_t *records, uint16_t *count);
