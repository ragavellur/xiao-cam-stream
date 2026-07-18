#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>
#include "esp_camera.h"

#define CAMERA_MODEL_XIAO_ESP32S3

// OV3660 pin mapping for XIAO ESP32S3 Sense
#define PWDN_PIN     -1
#define RESET_PIN    -1
#define XCLK_PIN     10
#define SIOD_PIN     40
#define SIOC_PIN     39
#define Y9_PIN       48
#define Y8_PIN       11
#define Y7_PIN       12
#define Y6_PIN       14
#define Y5_PIN       16
#define Y4_PIN       18
#define Y3_PIN       17
#define Y2_PIN       15
#define VSYNC_PIN    38
#define HREF_PIN     47
#define PCLK_PIN     13

// I2S PDM Microphone pins (onboard)
#define I2S_MIC_SCK_PIN  -1
#define I2S_MIC_WS_PIN   -1
#define I2S_MIC_SD_PIN    43
#define I2S_MIC_SD_IN_PIN 44
#define I2S_MIC_CHANNEL   I2S_CHANNEL_0
#define I2S_MIC_PORT      I2S_NUM_0

// LED
#define BUILTIN_LED  21

// Default AP credentials
#define DEFAULT_AP_SSID     "XIAO-Setup"
#define DEFAULT_AP_PASS     "xiaocam123"
#define DEFAULT_AP_IP       "192.168.4.1"

// Default stream server
#define DEFAULT_STREAM_SERVER  "stream1.vellur.in"
#define DEFAULT_STREAM_PORT    9000

// Default camera settings — VGA with good quality
#define DEFAULT_RESOLUTION  FRAMESIZE_VGA
#define DEFAULT_FPS         10

// Camera quality defaults
#define DEFAULT_JPEG_QUALITY  10
#define DEFAULT_XCLK_FREQ     20000000

// Audio settings
#define AUDIO_SAMPLE_RATE   16000
#define AUDIO_BITS_PER_SAMPLE 16
#define AUDIO_BUFFER_SIZE   1024
#define AUDIO_I2S_BCK_PIN   -1
#define AUDIO_I2S_WS_PIN    -1
#define AUDIO_I2S_DO_PIN    -1
#define AUDIO_I2S_DI_PIN    44
#define AUDIO_I2S_CLK_PIN   43

// WiFi settings
#define WIFI_CONNECT_TIMEOUT_MS  15000
#define AP_CHANNEL               1
#define AP_MAX_CONNECTIONS       4

// Stream protocol
#define STREAM_MAGIC       "XCMV"
#define STREAM_VERSION     1
#define STREAM_MAGIC_LEN   4
#define STREAM_DEVICE_ID_LEN  16
#define STREAM_DEVICE_NAME_LEN 32

// Packet types
#define PKT_TYPE_VIDEO   0x01
#define PKT_TYPE_AUDIO   0x02

// Pipeline settings
#define STREAM_QUEUE_DEPTH      10
#define STREAM_SEND_BUFFER_SIZE 4096
#define STREAM_CORE_CAPTURE     1
#define STREAM_CORE_SEND        0
#define TASK_CAPTURE_PRIORITY   5
#define TASK_SEND_PRIORITY      4
#define TASK_STACK_CAPTURE      8192
#define TASK_STACK_SEND         4096

// NVS namespace
#define NVS_NAMESPACE    "xiao-cam"

struct DeviceConfig {
    char wifi_ssid[64];
    char wifi_pass[64];
    char stream_server[64];
    uint16_t stream_port;
    uint8_t camera_res;
    uint8_t fps_target;
    char device_name[32];
    bool configured;
};

#endif
