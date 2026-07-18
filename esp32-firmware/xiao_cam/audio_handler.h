#ifndef AUDIO_HANDLER_H
#define AUDIO_HANDLER_H

#include <stddef.h>
#include <stdint.h>
#include "config.h"

bool audioInit();
int16_t* audioCapture(size_t* bytes_read);
void audioStop();
bool audioIsInitialized();

#endif
