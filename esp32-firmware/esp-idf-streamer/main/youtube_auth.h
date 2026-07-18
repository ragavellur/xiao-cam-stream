#pragma once

#include "nvs_storage.h"

void youtube_auth_init(const streamer_config_t *config);
bool youtube_auth_start_stream(void);
void youtube_auth_stop_stream(void);
bool youtube_auth_is_streaming(void);
