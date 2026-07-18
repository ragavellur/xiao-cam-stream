#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "config.h"

void webServerStart(const DeviceConfig* config, bool (*startFn)(), void (*stopFn)());
void webServerStop();
void webServerHandleClient();

#endif
