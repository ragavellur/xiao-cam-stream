#pragma once

#include <stdint.h>

typedef struct {
    char stream_key[256];
    char ec2_relay_ip[64];
    uint16_t ec2_relay_port;
} stream_config_t;
