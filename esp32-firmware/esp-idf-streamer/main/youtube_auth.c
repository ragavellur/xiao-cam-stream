#include "youtube_auth.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "youtube_auth";

static char s_ec2_ip[64] = {0};
static uint16_t s_ec2_port = 8080;
static char s_stream_key[256] = {0};
static bool s_streaming = false;

void youtube_auth_init(const streamer_config_t *config)
{
    strncpy(s_ec2_ip, config->ec2_relay_ip, sizeof(s_ec2_ip) - 1);
    s_ec2_port = config->ec2_relay_port;
    strncpy(s_stream_key, config->stream_key, sizeof(s_stream_key) - 1);
    ESP_LOGI(TAG, "Stream config: EC2=%s:%d, key=%s", s_ec2_ip, s_ec2_port,
             s_stream_key[0] ? "(set)" : "(empty)");
}

bool youtube_auth_start_stream(void)
{
    if (s_streaming) return true;
    if (!s_stream_key[0]) {
        ESP_LOGE(TAG, "No stream key configured");
        return false;
    }

    char url[128];
    snprintf(url, sizeof(url), "http://%s:%d/api/stream/start", s_ec2_ip, s_ec2_port);

    char post_data[512];
    snprintf(post_data, sizeof(post_data),
             "{\"stream_key\":\"%s\",\"title\":\"ESP32 Stream\"}", s_stream_key);

    esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return false;

    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");

    esp_err_t err = esp_http_client_open(client, strlen(post_data));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return false;
    }

    esp_http_client_write(client, post_data, strlen(post_data));
    esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    s_streaming = (status == 200);
    ESP_LOGI(TAG, "Stream start: HTTP %d, streaming=%d", status, s_streaming);
    return s_streaming;
}

void youtube_auth_stop_stream(void)
{
    if (!s_streaming) return;

    char url[128];
    snprintf(url, sizeof(url), "http://%s:%d/api/stream/stop", s_ec2_ip, s_ec2_port);

    esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = 5000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client) {
        esp_http_client_set_method(client, HTTP_METHOD_POST);
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_open(client, 0);
        esp_http_client_write(client, "{}", 2);
        esp_http_client_fetch_headers(client);
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
    }

    s_streaming = false;
    ESP_LOGI(TAG, "Stream stopped");
}

bool youtube_auth_is_streaming(void)
{
    return s_streaming;
}
