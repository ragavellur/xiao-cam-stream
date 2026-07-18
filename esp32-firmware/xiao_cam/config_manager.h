#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include "config.h"

void configLoad(DeviceConfig* config);
void configSave(const DeviceConfig* config);
void configReset();
bool configIsValid();

#endif
