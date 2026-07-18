#pragma once

#include "esp_http_server.h"
#include <stdbool.h>
#include <stdint.h>

bool audio_stream_init(void);
bool audio_stream_start(httpd_handle_t server);
bool audio_stream_stop(void);
bool audio_stream_is_active(void);
