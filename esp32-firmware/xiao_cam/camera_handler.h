#ifndef CAMERA_HANDLER_H
#define CAMERA_HANDLER_H

#include "esp_camera.h"
#include "config.h"

bool cameraInit();
camera_fb_t* cameraCapture();
void cameraSetResolution(framesize_t res);
bool cameraIsInitialized();

#endif
