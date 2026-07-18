#include "stream_pipeline.h"
#include "config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include <string.h>

static const char* TAG = "PIPE";

static QueueHandle_t frameQueue = NULL;
static SemaphoreHandle_t statsMutex = NULL;
static uint32_t droppedCount = 0;
static uint32_t pushedCount = 0;
static uint32_t poppedCount = 0;
static volatile bool pipelineRunning = false;

bool pipelineInit(uint8_t queueDepth) {
    if (frameQueue) {
        pipelineDestroy();
    }

    frameQueue = xQueueCreate(queueDepth, sizeof(QueuedFrame));
    if (!frameQueue) {
        ESP_LOGE(TAG, "Failed to create frame queue");
        return false;
    }

    statsMutex = xSemaphoreCreateMutex();
    droppedCount = 0;
    pushedCount = 0;
    poppedCount = 0;
    pipelineRunning = true;

    ESP_LOGI(TAG, "Pipeline initialized, queue depth=%d", queueDepth);
    return true;
}

bool pipelinePush(uint8_t type, const uint8_t* data, size_t len, uint32_t timestamp) {
    if (!pipelineRunning || !frameQueue) return false;

    uint8_t* buf = (uint8_t*)heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        buf = (uint8_t*)malloc(len);
    }
    if (!buf) {
        ESP_LOGE(TAG, "Failed to allocate frame buffer (%d bytes)", len);
        return false;
    }
    memcpy(buf, data, len);

    QueuedFrame frame = {
        .type = type,
        .data = buf,
        .len = len,
        .timestamp = timestamp
    };

    if (xQueueSend(frameQueue, &frame, 0) != pdTRUE) {
        QueuedFrame dropped;
        xQueueReceive(frameQueue, &dropped, 0);
        free(dropped.data);
        xQueueSend(frameQueue, &frame, 0);

        if (statsMutex) xSemaphoreTake(statsMutex, portMAX_DELAY);
        droppedCount++;
        if (statsMutex) xSemaphoreGive(statsMutex);
    }

    if (statsMutex) xSemaphoreTake(statsMutex, portMAX_DELAY);
    pushedCount++;
    if (statsMutex) xSemaphoreGive(statsMutex);

    return true;
}

QueuedFrame pipelinePop(TickType_t timeout) {
    QueuedFrame frame = {0, NULL, 0, 0};

    if (!pipelineRunning || !frameQueue) return frame;

    if (xQueueReceive(frameQueue, &frame, timeout) == pdTRUE) {
        if (statsMutex) xSemaphoreTake(statsMutex, portMAX_DELAY);
        poppedCount++;
        if (statsMutex) xSemaphoreGive(statsMutex);
    }

    return frame;
}

void pipelineFree(QueuedFrame* frame) {
    if (frame && frame->data) {
        free(frame->data);
        frame->data = NULL;
        frame->len = 0;
    }
}

void pipelineFlush() {
    if (!frameQueue) return;

    QueuedFrame frame;
    int count = 0;
    while (xQueueReceive(frameQueue, &frame, 0) == pdTRUE) {
        free(frame.data);
        count++;
    }
    ESP_LOGI(TAG, "Flushed %d frames from queue", count);
}

uint8_t pipelineDepth() {
    if (!frameQueue) return 0;
    return (uint8_t)(uxQueueMessagesWaiting(frameQueue));
}

uint32_t pipelineDropped() {
    return droppedCount;
}

uint32_t pipelinePushed() {
    return pushedCount;
}

uint32_t pipelinePopped() {
    return poppedCount;
}

void pipelineDestroy() {
    pipelineRunning = false;

    if (frameQueue) {
        pipelineFlush();
        vQueueDelete(frameQueue);
        frameQueue = NULL;
    }

    if (statsMutex) {
        vSemaphoreDelete(statsMutex);
        statsMutex = NULL;
    }

    ESP_LOGI(TAG, "Pipeline destroyed (pushed=%lu, popped=%lu, dropped=%lu)",
             (unsigned long)pushedCount, (unsigned long)poppedCount, (unsigned long)droppedCount);
}
