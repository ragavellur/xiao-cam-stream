#include "wifi_manager.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "dhcpserver/dhcpserver.h"
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>

static const char *TAG = "wifi_mgr";

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1
#define MAX_RETRY          5
#define INTERNET_CHECK_URL "http://connectivitycheck.gstatic.com/generate_204"
#define WATCHDOG_INTERVAL_S 60
#define WATCHDOG_FAIL_MAX  3

static EventGroupHandle_t s_wifi_event_group;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static wifi_state_t s_current_state = WIFI_STATE_DISCONNECTED;
static wifi_state_cb_t s_state_callback = NULL;
static int s_retry_count = 0;
static char s_sta_ip[16] = "0.0.0.0";
static char s_ap_ip[16] = "192.168.4.1";
static uint32_t s_ap_ip_u32 = 0;
static bool s_wifi_started = false;
static bool s_should_connect = false;
static bool s_scanning = false;
static bool s_scan_done = false;
static wifi_ap_record_t s_scan_results[32];
static uint16_t s_scan_count = 0;
static char s_gw_ip[16] = "0.0.0.0";
static int s_watchdog_fail_count = 0;
static TaskHandle_t s_watchdog_task = NULL;

static void switch_to_ap_mode(void);

static void set_state(wifi_state_t new_state)
{
    if (s_current_state != new_state) {
        s_current_state = new_state;
        ESP_LOGI(TAG, "state -> %d", new_state);
        if (s_state_callback) {
            s_state_callback(new_state);
        }
    }
}

static void update_ap_dns(void)
{
    if (s_sta_netif == NULL || s_ap_netif == NULL) return;

    esp_netif_dns_info_t dns;
    if (esp_netif_get_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK &&
        dns.ip.u_addr.ip4.addr != 0) {
        esp_netif_set_dns_info(s_ap_netif, ESP_NETIF_DNS_MAIN, &dns);
        ESP_LOGI(TAG, "AP DNS set to " IPSTR, IP2STR(&dns.ip.u_addr.ip4));
    } else {
        dns.ip.u_addr.ip4.addr = ipaddr_addr("1.1.1.1");
        dns.ip.type = ESP_IPADDR_TYPE_V4;
        esp_netif_set_dns_info(s_ap_netif, ESP_NETIF_DNS_MAIN, &dns);
        ESP_LOGI(TAG, "AP DNS fallback to 1.1.1.1");
    }

    dhcps_offer_t dhcps_dns_value = OFFER_DNS;
    esp_netif_dhcps_option(s_ap_netif, ESP_NETIF_OP_SET,
                           ESP_NETIF_DOMAIN_NAME_SERVER,
                           &dhcps_dns_value, sizeof(dhcps_dns_value));
}

static void switch_to_ap_mode(void)
{
    ESP_LOGW(TAG, "Switching to AP mode for provisioning");
    s_should_connect = false;
    s_scanning = false;
    s_watchdog_fail_count = 0;

    if (s_wifi_started) {
        esp_wifi_stop();
        s_wifi_started = false;
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    wifi_config_t ap_config = {
        .ap = {
            .channel = 0,
            .max_connection = 4,
            .authmode = WIFI_AUTH_OPEN,
        },
    };
    strncpy((char *)ap_config.ap.ssid, CONFIG_WIFI_AP_SSID, sizeof(ap_config.ap.ssid));

    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap_config);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);
    s_wifi_started = true;

    esp_netif_ip_info_t ap_ip = {
        .ip.addr      = ipaddr_addr("192.168.4.1"),
        .netmask.addr = ipaddr_addr("255.255.255.0"),
        .gw.addr      = ipaddr_addr("192.168.4.1"),
    };
    esp_netif_dhcps_stop(s_ap_netif);
    esp_netif_set_ip_info(s_ap_netif, &ap_ip);
    esp_netif_dhcps_start(s_ap_netif);
    s_ap_ip_u32 = ap_ip.ip.addr;

    set_state(WIFI_STATE_AP_MODE);
    ESP_LOGW(TAG, "AP mode active: connect to %s to reconfigure WiFi", CONFIG_WIFI_AP_SSID);
}

static void connectivity_watchdog(void *arg)
{
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(WATCHDOG_INTERVAL_S * 1000));

        if (s_current_state != WIFI_STATE_CONNECTED) continue;
        if (s_gw_ip[0] == '0') continue;

        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
        if (sock < 0) {
            ESP_LOGE(TAG, "watchdog: socket create failed errno %d", errno);
            s_watchdog_fail_count++;
            if (s_watchdog_fail_count >= WATCHDOG_FAIL_MAX) {
                ESP_LOGW(TAG, "watchdog: connectivity lost, reconnecting WiFi");
                s_retry_count = 0;
                s_should_connect = true;
                esp_wifi_disconnect();
                vTaskDelay(pdMS_TO_TICKS(1000));
                esp_wifi_connect();
                s_watchdog_fail_count = 0;
            }
            continue;
        }

        struct sockaddr_in dest = {
            .sin_family = AF_INET,
            .sin_port = htons(80),
            .sin_addr.s_addr = inet_addr(s_gw_ip),
        };
        struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        int err = connect(sock, (struct sockaddr *)&dest, sizeof(dest));
        close(sock);

        if (err != 0) {
            ESP_LOGW(TAG, "watchdog: gateway unreachable (errno %d), fail %d/%d",
                     errno, s_watchdog_fail_count + 1, WATCHDOG_FAIL_MAX);
            s_watchdog_fail_count++;
            if (s_watchdog_fail_count >= WATCHDOG_FAIL_MAX) {
                ESP_LOGW(TAG, "watchdog: reconnecting WiFi");
                s_retry_count = 0;
                s_should_connect = true;
                esp_wifi_disconnect();
                vTaskDelay(pdMS_TO_TICKS(1000));
                esp_wifi_connect();
                s_watchdog_fail_count = 0;
            }
        } else {
            if (s_watchdog_fail_count > 0) {
                ESP_LOGI(TAG, "watchdog: gateway reachable again");
            }
            s_watchdog_fail_count = 0;
        }
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT) {
        switch (event_id) {
            case WIFI_EVENT_STA_START:
                if (s_should_connect && !s_scanning) {
                    esp_wifi_connect();
                }
                break;
            case WIFI_EVENT_STA_DISCONNECTED: {
                if (s_scanning) break;
                if (s_should_connect) {
                    s_retry_count++;
                    ESP_LOGI(TAG, "STA disconnect, retry %d", s_retry_count);
                    vTaskDelay(pdMS_TO_TICKS(2000));
                    esp_wifi_connect();
                }
                break;
            }
            case WIFI_EVENT_AP_START: {
                esp_netif_ip_info_t ip_info;
                if (s_ap_netif && esp_netif_get_ip_info(s_ap_netif, &ip_info) == ESP_OK) {
                    s_ap_ip_u32 = ip_info.ip.addr;
                    snprintf(s_ap_ip, sizeof(s_ap_ip), IPSTR, IP2STR(&ip_info.ip));
                }
                ESP_LOGI(TAG, "AP started: %s", s_ap_ip);
                update_ap_dns();
                break;
            }
            case WIFI_EVENT_AP_STACONNECTED:
                ESP_LOGI(TAG, "AP client connected");
                break;
            case WIFI_EVENT_AP_STADISCONNECTED:
                ESP_LOGI(TAG, "AP client disconnected");
                break;
            case WIFI_EVENT_SCAN_DONE:
                s_scan_count = 32;
                esp_wifi_scan_get_ap_records(&s_scan_count, s_scan_results);
                s_scan_done = true;
                s_scanning = false;
                ESP_LOGI(TAG, "Scan done: %d networks", s_scan_count);
                if (s_should_connect && !s_scanning) {
                    esp_wifi_connect();
                }
                break;
            default:
                break;
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        snprintf(s_sta_ip, sizeof(s_sta_ip), IPSTR, IP2STR(&event->ip_info.ip));
        snprintf(s_gw_ip, sizeof(s_gw_ip), IPSTR, IP2STR(&event->ip_info.gw));
        ESP_LOGI(TAG, "STA got IP: %s gw=%s", s_sta_ip, s_gw_ip);
        s_retry_count = 0;
        s_watchdog_fail_count = 0;

        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        set_state(WIFI_STATE_CONNECTED);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_LOST_IP) {
        ESP_LOGW(TAG, "STA lost IP — DHCP renewal failed");
        xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        s_watchdog_fail_count++;
    }
}

void wifi_manager_init(wifi_state_cb_t state_callback)
{
    s_wifi_event_group = xEventGroupCreate();
    s_state_callback = state_callback;

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_LOST_IP, &wifi_event_handler, NULL, NULL));

    ESP_LOGI(TAG, "Init complete, AP=%s", CONFIG_WIFI_AP_SSID);
}

static void start_wifi_with_configs(wifi_mode_t mode, wifi_config_t *ap_cfg,
                                     wifi_config_t *sta_cfg, bool connect)
{
    if (s_wifi_started) return;

    s_should_connect = connect;

    esp_wifi_set_mode(mode);

    if (ap_cfg && (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA)) {
        esp_wifi_set_config(WIFI_IF_AP, ap_cfg);
    }
    if (sta_cfg && (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA)) {
        esp_wifi_set_config(WIFI_IF_STA, sta_cfg);
    }

    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);
    ESP_LOGI(TAG, "WiFi started, mode=%d, power save disabled", mode);
    s_wifi_started = true;

    if (connect && s_current_state == WIFI_STATE_DISCONNECTED) {
        if (s_watchdog_task == NULL) {
            xTaskCreatePinnedToCore(connectivity_watchdog, "wifi_wdog", 3072, NULL, 3, &s_watchdog_task, 0);
        }
    }
}

bool wifi_manager_start_ap(const char *ssid, const char *password)
{
    ESP_LOGI(TAG, "AP-only: %s", ssid);
    s_retry_count = 0;
    s_watchdog_fail_count = 0;

    wifi_config_t ap_config = {
        .ap = {
            .channel = 0,
            .max_connection = 4,
            .authmode = (password && password[0]) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
        },
    };
    strncpy((char *)ap_config.ap.ssid, ssid, sizeof(ap_config.ap.ssid));
    if (password && password[0]) {
        strncpy((char *)ap_config.ap.password, password, sizeof(ap_config.ap.password));
    }

    start_wifi_with_configs(WIFI_MODE_AP, &ap_config, NULL, false);

    esp_netif_ip_info_t ap_ip = {
        .ip.addr      = ipaddr_addr("192.168.4.1"),
        .netmask.addr = ipaddr_addr("255.255.255.0"),
        .gw.addr      = ipaddr_addr("192.168.4.1"),
    };
    esp_netif_dhcps_stop(s_ap_netif);
    esp_netif_set_ip_info(s_ap_netif, &ap_ip);
    esp_netif_dhcps_start(s_ap_netif);
    s_ap_ip_u32 = ap_ip.ip.addr;

    set_state(WIFI_STATE_AP_MODE);
    return true;
}

bool wifi_manager_start_sta(const char *ssid, const char *password)
{
    ESP_LOGI(TAG, "STA-only: connecting to %s", ssid);
    s_retry_count = 0;

    wifi_config_t sta_config = {0};
    strncpy((char *)sta_config.sta.ssid, ssid, sizeof(sta_config.sta.ssid));
    strncpy((char *)sta_config.sta.password, password, sizeof(sta_config.sta.password));
    sta_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    start_wifi_with_configs(WIFI_MODE_STA, NULL, &sta_config, true);

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT, pdFALSE, pdFALSE, pdMS_TO_TICKS(25000));

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "STA connected to %s", ssid);
        return true;
    }

    ESP_LOGW(TAG, "Failed to connect to %s", ssid);
    s_should_connect = false;
    return false;
}

bool wifi_manager_start_ap_sta(const char *ap_ssid, const char *ap_pass,
                               const char *sta_ssid, const char *sta_pass)
{
    wifi_config_t ap_config = {
        .ap = {
            .channel = 0,
            .max_connection = 4,
            .authmode = (ap_pass && ap_pass[0]) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
        },
    };
    strncpy((char *)ap_config.ap.ssid, ap_ssid, sizeof(ap_config.ap.ssid));
    if (ap_pass && ap_pass[0]) {
        strncpy((char *)ap_config.ap.password, ap_pass, sizeof(ap_config.ap.password));
    }

    wifi_config_t sta_config = {0};
    if (sta_ssid && sta_ssid[0]) {
        strncpy((char *)sta_config.sta.ssid, sta_ssid, sizeof(sta_config.sta.ssid));
        strncpy((char *)sta_config.sta.password, sta_pass ? sta_pass : "", sizeof(sta_config.sta.password));
        sta_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }

    start_wifi_with_configs(WIFI_MODE_APSTA, &ap_config, &sta_config, (sta_ssid && sta_ssid[0]));

    set_state(WIFI_STATE_AP_STA_MODE);
    return true;
}

wifi_state_t wifi_manager_get_state(void)
{
    return s_current_state;
}

bool wifi_manager_is_connected(void)
{
    return s_current_state == WIFI_STATE_CONNECTED;
}

char *wifi_manager_get_ip(void)
{
    if (s_current_state == WIFI_STATE_CONNECTED) return s_sta_ip;
    return s_ap_ip;
}

char *wifi_manager_get_ap_ip(void)
{
    return s_ap_ip;
}

int wifi_manager_get_rssi(void)
{
    wifi_ap_record_t ap_info;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        return ap_info.rssi;
    }
    return -127;
}

bool wifi_manager_check_internet(void)
{
    esp_http_client_config_t config = {
        .url = INTERNET_CHECK_URL,
        .timeout_ms = 5000,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return false;

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        esp_http_client_cleanup(client);
        return false;
    }
    esp_http_client_fetch_headers(client);
    int status_code = esp_http_client_get_status_code(client);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    bool ok = (status_code == 204 || status_code == 302 ||
               (status_code >= 200 && status_code < 400));
    ESP_LOGI(TAG, "Internet: %s (HTTP %d)", ok ? "OK" : "FAIL", status_code);
    return ok;
}

void wifi_manager_start_scan(void)
{
    if (s_scanning) {
        ESP_LOGW(TAG, "Scan already in progress");
        return;
    }
    s_scan_done = false;
    s_scanning = true;

    wifi_scan_config_t scan_config = {
        .ssid = NULL, .bssid = NULL, .channel = 0, .show_hidden = false,
    };
    esp_err_t err = esp_wifi_scan_start(&scan_config, false);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Scan start failed: %s", esp_err_to_name(err));
        s_scanning = false;
    }
}

bool wifi_manager_is_scanning(void)
{
    return s_scanning;
}

bool wifi_manager_is_scan_done(void)
{
    return s_scan_done;
}

esp_err_t wifi_manager_get_scan_results(wifi_ap_record_t *records, uint16_t *count)
{
    if (!records || !count || *count == 0) return ESP_ERR_INVALID_ARG;
    if (!s_scan_done) return ESP_ERR_NOT_FINISHED;

    uint16_t copy_count = (*count < s_scan_count) ? *count : s_scan_count;
    memcpy(records, s_scan_results, copy_count * sizeof(wifi_ap_record_t));
    *count = copy_count;
    return ESP_OK;
}
