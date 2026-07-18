#include "config_manager.h"
#include <Preferences.h>
#include "esp_log.h"
#include <string.h>

static const char* TAG = "CONFIG";
static Preferences prefs;

void configLoad(DeviceConfig* config) {
    memset(config, 0, sizeof(DeviceConfig));

    prefs.begin(NVS_NAMESPACE, true);

    config->configured = prefs.getBool("configured", false);

    prefs.getString("wifi_ssid", config->wifi_ssid, sizeof(config->wifi_ssid));
    prefs.getString("wifi_pass", config->wifi_pass, sizeof(config->wifi_pass));
    prefs.getString("stream_srv", config->stream_server, sizeof(config->stream_server));

    if (strlen(config->stream_server) == 0) {
        strncpy(config->stream_server, DEFAULT_STREAM_SERVER, sizeof(config->stream_server) - 1);
    }

    config->stream_port = prefs.getUShort("stream_port", DEFAULT_STREAM_PORT);
    config->camera_res = prefs.getUChar("camera_res", (uint8_t)DEFAULT_RESOLUTION);
    config->fps_target = prefs.getUChar("fps_target", DEFAULT_FPS);

    if (config->fps_target == 0) config->fps_target = DEFAULT_FPS;

    prefs.getString("device_name", config->device_name, sizeof(config->device_name));

    if (strlen(config->device_name) == 0) {
        strncpy(config->device_name, "xiaocam", sizeof(config->device_name) - 1);
    }

    prefs.end();

    ESP_LOGI(TAG, "Config loaded: ssid=%s, server=%s:%d, res=%d, fps=%d, name=%s, valid=%d",
             config->wifi_ssid, config->stream_server, config->stream_port,
             config->camera_res, config->fps_target, config->device_name,
             configIsValid());
}

void configSave(const DeviceConfig* config) {
    prefs.begin(NVS_NAMESPACE, false);

    prefs.putBool("configured", config->configured);
    prefs.putString("wifi_ssid", config->wifi_ssid);
    prefs.putString("wifi_pass", config->wifi_pass);
    prefs.putString("stream_srv", config->stream_server);
    prefs.putUShort("stream_port", config->stream_port);
    prefs.putUChar("camera_res", config->camera_res);
    prefs.putUChar("fps_target", config->fps_target);
    prefs.putString("device_name", config->device_name);

    prefs.end();

    ESP_LOGI(TAG, "Config saved: ssid=%s, server=%s:%d, res=%d, fps=%d, name=%s",
             config->wifi_ssid, config->stream_server, config->stream_port,
             config->camera_res, config->fps_target, config->device_name);
}

void configReset() {
    prefs.begin(NVS_NAMESPACE, false);
    prefs.clear();
    prefs.end();
    ESP_LOGI(TAG, "Config cleared");
}

bool configIsValid() {
    prefs.begin(NVS_NAMESPACE, true);
    char ssid[64] = {0};
    prefs.getString("wifi_ssid", ssid, sizeof(ssid));
    bool valid = prefs.getBool("configured", false) && strlen(ssid) > 0;
    prefs.end();
    return valid;
}
