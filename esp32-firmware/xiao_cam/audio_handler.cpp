#include "audio_handler.h"
#include "driver/i2s_pdm.h"
#include "driver/i2s_common.h"
#include "esp_log.h"
#include <Arduino.h>
#include <stdlib.h>

static const char* TAG = "AUDIO";
static i2s_chan_handle_t rx_handle = NULL;
static bool audioInitialized = false;

bool audioInit() {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 4;
    chan_cfg.dma_frame_num = AUDIO_BUFFER_SIZE;

    esp_err_t err = i2s_new_channel(&chan_cfg, NULL, &rx_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create I2S channel: %d", err);
        return false;
    }

    i2s_pdm_rx_config_t pdm_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = I2S_GPIO_UNUSED,
            .ws = I2S_GPIO_UNUSED,
            .dout = I2S_GPIO_UNUSED,
            .din = (gpio_num_t)AUDIO_I2S_DI_PIN,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    err = i2s_channel_init_pdm_mode(rx_handle, &pdm_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to init I2S PDM mode: %d", err);
        i2s_del_channel(rx_handle);
        rx_handle = NULL;
        return false;
    }

    err = i2s_channel_enable(rx_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to enable I2S channel: %d", err);
        i2s_del_channel(rx_handle);
        rx_handle = NULL;
        return false;
    }

    audioInitialized = true;
    ESP_LOGI(TAG, "Audio initialized (PDM): %d Hz, 16-bit mono", AUDIO_SAMPLE_RATE);
    return true;
}

int16_t* audioCapture(size_t* bytes_read) {
    if (!audioInitialized || !rx_handle) {
        *bytes_read = 0;
        return NULL;
    }

    size_t buffer_size = AUDIO_BUFFER_SIZE * sizeof(int16_t);
    int16_t* buffer = (int16_t*)heap_caps_malloc(buffer_size, MALLOC_CAP_DMA);
    if (!buffer) {
        buffer = (int16_t*)malloc(buffer_size);
    }
    if (!buffer) {
        ESP_LOGE(TAG, "Failed to allocate audio buffer");
        *bytes_read = 0;
        return NULL;
    }

    size_t bytes_read_raw = 0;
    esp_err_t err = i2s_channel_read(rx_handle, buffer, buffer_size, &bytes_read_raw, 1000 / portTICK_PERIOD_MS);

    if (err != ESP_OK || bytes_read_raw == 0) {
        free(buffer);
        *bytes_read = 0;
        return NULL;
    }

    *bytes_read = bytes_read_raw;
    return buffer;
}

void audioStop() {
    if (rx_handle) {
        i2s_channel_disable(rx_handle);
        i2s_del_channel(rx_handle);
        rx_handle = NULL;
    }
    audioInitialized = false;
    ESP_LOGI(TAG, "Audio stopped");
}

bool audioIsInitialized() {
    return audioInitialized;
}
