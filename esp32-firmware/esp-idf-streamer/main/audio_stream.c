#include "audio_stream.h"
#include "esp_log.h"
#include "driver/i2s_pdm.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>
#include <sys/socket.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>

static const char *TAG = "audio_stream";

#define MIC_CLK_PIN      42
#define MIC_DATA_PIN     41
#define SAMPLE_RATE      16000
#define PCM_BUF_SIZE     960
#define DMA_BUF_COUNT    6
#define DMA_BUF_LEN      1024

static i2s_chan_handle_t s_rx_handle = NULL;
static volatile bool s_audio_active = false;
static int s_client_fds[8];
static int s_client_count = 0;
static SemaphoreHandle_t s_client_mutex = NULL;

static void audio_capture_task(void *arg)
{
    ESP_LOGI(TAG, "Audio capture task started");
    int16_t pcm_buf[PCM_BUF_SIZE];

    while (s_audio_active) {
        size_t bytes_read = 0;
        esp_err_t err = i2s_channel_read(s_rx_handle, pcm_buf, sizeof(pcm_buf),
                                          &bytes_read, pdMS_TO_TICKS(500));
        if (err != ESP_OK || bytes_read == 0) {
            continue;
        }

        int samples = bytes_read / sizeof(int16_t);
        for (int i = 0; i < samples; i++) {
            pcm_buf[i] = (int16_t)((uint16_t)pcm_buf[i] ^ 0x8000);
        }

        xSemaphoreTake(s_client_mutex, portMAX_DELAY);
        for (int i = s_client_count - 1; i >= 0; i--) {
            int fd = s_client_fds[i];
            char header[64];
            int hlen = snprintf(header, sizeof(header),
                "Content-Type: audio/pcm\r\n"
                "Content-Length: %d\r\n\r\n", (int)bytes_read);

            if (send(fd, header, hlen, 0) < 0 ||
                send(fd, (const char *)pcm_buf, bytes_read, 0) < 0) {
                close(fd);
                s_client_fds[i] = s_client_fds[--s_client_count];
            }
        }
        xSemaphoreGive(s_client_mutex);
    }

    ESP_LOGI(TAG, "Audio capture task stopped");
    vTaskDelete(NULL);
}

static void audio_client_task(void *arg)
{
    int fd = (int)(intptr_t)arg;

    const char *resp =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: multipart/x-mixed-replace;boundary=audioboundary\r\n"
        "Cache-Control: no-cache\r\n"
        "Access-Control-Allow-Origin: *\r\n\r\n";
    send(fd, resp, strlen(resp), 0);

    xSemaphoreTake(s_client_mutex, portMAX_DELAY);
    if (s_client_count < 8) {
        s_client_fds[s_client_count++] = fd;
        ESP_LOGI(TAG, "Audio client added (total: %d)", s_client_count);
    } else {
        close(fd);
        ESP_LOGW(TAG, "Audio client rejected (full)");
    }
    xSemaphoreGive(s_client_mutex);

    while (s_audio_active) {
        vTaskDelay(pdMS_TO_TICKS(1000));

        xSemaphoreTake(s_client_mutex, portMAX_DELAY);
        bool found = false;
        for (int i = 0; i < s_client_count; i++) {
            if (s_client_fds[i] == fd) { found = true; break; }
        }
        xSemaphoreGive(s_client_mutex);
        if (!found) break;
    }

    vTaskDelete(NULL);
}

static void audio_server_task(void *arg)
{
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        ESP_LOGE(TAG, "Audio socket failed");
        vTaskDelete(NULL);
        return;
    }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(82),
    };
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "Audio bind failed");
        close(srv);
        vTaskDelete(NULL);
        return;
    }
    listen(srv, 3);
    ESP_LOGI(TAG, "Audio server on port 82");

    while (s_audio_active) {
        struct sockaddr_in peer;
        socklen_t plen = sizeof(peer);
        int cl = accept(srv, (struct sockaddr *)&peer, &plen);
        if (cl < 0) break;
        ESP_LOGI(TAG, "Audio client from %s", inet_ntoa(peer.sin_addr));
        xTaskCreatePinnedToCore(audio_client_task, "aucli", 2048,
                                (void *)(intptr_t)cl, 5, NULL, 0);
    }
    close(srv);
    vTaskDelete(NULL);
}

bool audio_stream_init(void)
{
    if (s_client_mutex == NULL) {
        s_client_mutex = xSemaphoreCreateMutex();
    }

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;
    chan_cfg.dma_desc_num = DMA_BUF_COUNT;
    chan_cfg.dma_frame_num = DMA_BUF_LEN;
    esp_err_t err = i2s_new_channel(&chan_cfg, NULL, &s_rx_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2S new channel failed: %d", err);
        return false;
    }

    i2s_pdm_rx_config_t pdm_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                    I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = MIC_CLK_PIN,
            .din = MIC_DATA_PIN,
            .invert_flags.clk_inv = true,
        },
    };
    err = i2s_channel_init_pdm_rx_mode(s_rx_handle, &pdm_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2S PDM RX init failed: %d", err);
        return false;
    }

    ESP_LOGI(TAG, "Audio init OK: PDM mic on GPIO %d/%d, %dHz 16-bit mono",
             MIC_CLK_PIN, MIC_DATA_PIN, SAMPLE_RATE);
    return true;
}

bool audio_stream_start(httpd_handle_t server)
{
    if (!s_rx_handle) return false;

    esp_err_t err = i2s_channel_enable(s_rx_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2S enable failed: %d", err);
        return false;
    }

    s_audio_active = true;
    xTaskCreatePinnedToCore(audio_capture_task, "aumic", 4096, NULL, 6, NULL, 0);
    xTaskCreatePinnedToCore(audio_server_task, "ausrv", 3072, NULL, 5, NULL, 0);

    ESP_LOGI(TAG, "Audio streaming started");
    return true;
}

bool audio_stream_stop(void)
{
    s_audio_active = false;
    if (s_rx_handle) i2s_channel_disable(s_rx_handle);
    ESP_LOGI(TAG, "Audio streaming stopped");
    return true;
}

bool audio_stream_is_active(void) { return s_audio_active; }
