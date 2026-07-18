#ifndef STREAM_CLIENT_H
#define STREAM_CLIENT_H

#include <stdint.h>
#include <stddef.h>
#include "config.h"

bool streamConnect(const char* server, uint16_t port);
bool streamSendFrame(uint8_t type, const uint8_t* data, size_t len);
void streamDisconnect();
bool streamIsConnected();
void streamReconnect();
bool streamEnsureDeviceId(char* device_id_out, size_t out_len);
void streamSetConfig(const char* server, uint16_t port, const char* device_name);

#endif
