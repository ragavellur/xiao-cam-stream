#ifndef STREAM_PIPELINE_H
#define STREAM_PIPELINE_H

#include <stdint.h>
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

struct QueuedFrame {
    uint8_t type;
    uint8_t* data;
    size_t len;
    uint32_t timestamp;
};

bool pipelineInit(uint8_t queueDepth);
bool pipelinePush(uint8_t type, const uint8_t* data, size_t len, uint32_t timestamp);
QueuedFrame pipelinePop(TickType_t timeout);
void pipelineFree(QueuedFrame* frame);
void pipelineFlush();
uint8_t pipelineDepth();
uint32_t pipelineDropped();
uint32_t pipelinePushed();
uint32_t pipelinePopped();
void pipelineDestroy();

#endif
