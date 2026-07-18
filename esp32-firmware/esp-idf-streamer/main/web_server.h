#pragma once

#include "esp_http_server.h"
#include "nvs_storage.h"

void web_server_init(const streamer_config_t *config);
httpd_handle_t web_server_start(void);
void web_server_stop(void);
