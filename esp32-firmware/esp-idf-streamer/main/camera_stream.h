#pragma once

#include "esp_http_server.h"
#include <stdbool.h>
#include <stdint.h>

bool camera_stream_init(uint16_t resolution, uint8_t quality);
bool camera_stream_start(httpd_handle_t server);
bool camera_stream_stop(void);
bool camera_stream_is_active(void);
bool camera_stream_push_start(const char *relay_ip, uint16_t relay_port);
bool camera_stream_push_stop(void);
bool camera_stream_push_is_active(void);
