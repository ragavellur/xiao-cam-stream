#include "web_server.h"
#include "wifi_manager.h"
#include "camera_stream.h"
#include "nvs_storage.h"
#include "esp_camera.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "cJSON.h"
#include <string.h>

static const char *TAG = "web_server";
static httpd_handle_t s_server = NULL;
static streamer_config_t s_config;

extern bool main_is_streaming(void);

static const char INDEX_HTML[] = "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>ESP32 Camera</title>"
"<style>"
"*{margin:0;padding:0;box-sizing:border-box}"
"body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#0f0f0f;color:#e0e0e0;min-height:100vh}"
".container{max-width:480px;margin:0 auto;padding:16px}"
"h1{text-align:center;font-size:20px;padding:16px 0;color:#ff4444}"
".card{background:#1a1a1a;border-radius:12px;padding:16px;margin-bottom:12px}"
".card h2{font-size:14px;color:#888;text-transform:uppercase;margin-bottom:12px;letter-spacing:1px}"
".status{display:flex;justify-content:space-between;align-items:center;padding:8px 0;border-bottom:1px solid #2a2a2a}"
".status:last-child{border-bottom:none}"
".status .label{color:#aaa;font-size:13px}"
".status .value{font-size:13px;font-weight:600}"
".connected{color:#4caf50}"
".disconnected{color:#f44336}"
".pending{color:#ff9800}"
"input[type=text],input[type=password],select{width:100%;padding:10px 12px;background:#2a2a2a;border:1px solid #3a3a3a;border-radius:8px;color:#fff;font-size:14px;margin-bottom:8px}"
"input:focus,select:focus{outline:none;border-color:#ff4444}"
"button{width:100%;padding:12px;border:none;border-radius:8px;font-size:14px;font-weight:600;cursor:pointer;margin-bottom:8px}"
".btn-primary{background:#ff4444;color:#fff}"
".btn-primary:hover{background:#cc3333}"
".btn-secondary{background:#2a2a2a;color:#ccc;border:1px solid #3a3a3a}"
".btn-secondary:hover{background:#3a3a3a}"
".toggle-wrap{display:flex;align-items:center;gap:10px;margin-bottom:12px}"
".toggle{position:relative;width:44px;height:24px;flex-shrink:0}"
".toggle input{opacity:0;width:0;height:0}"
".toggle .slider{position:absolute;top:0;left:0;right:0;bottom:0;background:#333;border-radius:12px;cursor:pointer;transition:.2s}"
".toggle .slider:before{content:'';position:absolute;height:18px;width:18px;left:3px;bottom:3px;background:#888;border-radius:50%;transition:.2s}"
".toggle input:checked+.slider{background:#ff4444}"
".toggle input:checked+.slider:before{background:#fff;transform:translateX(20px)}"
".toggle-label{font-size:13px;color:#ccc}"
".preview{width:100%;border-radius:8px;background:#000;min-height:200px;display:flex;align-items:center;justify-content:center;color:#555}"
".preview img{width:100%;border-radius:8px}"
".tab-bar{display:flex;gap:4px;margin-bottom:12px}"
".tab{flex:1;padding:8px;text-align:center;background:#1a1a1a;border-radius:8px;cursor:pointer;font-size:12px;color:#888}"
".tab.active{background:#ff4444;color:#fff}"
".hidden{display:none}"
".scan-list{max-height:200px;overflow-y:auto}"
".scan-item{padding:10px 12px;background:#2a2a2a;border-radius:8px;margin-bottom:4px;cursor:pointer;display:flex;justify-content:space-between}"
".scan-item:hover{background:#3a3a3a}"
".scan-item .rssi{color:#888;font-size:12px}"
".loader{border:3px solid #2a2a2a;border-top:3px solid #ff4444;border-radius:50%;width:24px;height:24px;animation:spin 1s linear infinite;margin:0 auto}"
"@keyframes spin{0%{transform:rotate(0)}100%{transform:rotate(360deg)}}"
".tag{display:inline-block;padding:2px 8px;border-radius:4px;font-size:11px;font-weight:600;margin-left:6px}"
".tag-green{background:#1b5e20;color:#4caf50}"
".tag-red{background:#4c0000;color:#f44336}"
"</style></head><body>"
"<div class='container'>"
"<h1>ESP32 Camera</h1>"

"<div class='tab-bar'>"
"<div class='tab active' onclick='showTab(\"status\")'>Status</div>"
"<div class='tab' onclick='showTab(\"wifi\")'>WiFi</div>"
"<div class='tab' onclick='showTab(\"settings\")'>Settings</div>"
"</div>"

"<div id='tab-status' class='card'>"
"<h2>System Status</h2>"
"<div class='status'><span class='label'>WiFi</span><span class='value' id='wifi-status'>--</span></div>"
"<div class='status'><span class='label'>IP Address</span><span class='value' id='ip-addr'>--</span></div>"
"<div class='status'><span class='label'>Relay IP</span><span class='value' id='relay-ip'>--</span></div>"
"<div class='status'><span class='label'>Stream</span><span class='value' id='stream-status'>--</span></div>"
"<div class='status'><span class='label'>Frame Age</span><span class='value' id='frame-age'>--</span></div>"
"<div class='status'><span class='label'>Uptime</span><span class='value' id='uptime'>--</span></div>"
"</div>"

"<div id='go-live-card' class='card'>"
"<button class='btn-success' id='btn-go-live' onclick='goLive()'>GO LIVE</button>"
"<button class='btn-danger' id='btn-stop' onclick='stopLive()' style='display:none'>STOP</button>"
"</div>"

"<div id='preview-card' class='card'>"
"<h2>Live Preview</h2>"
"<div class='preview' id='preview-box'><button class='btn-secondary' onclick='startPreview()' id='btn-preview'>Start Preview</button></div>"
"</div>"

"<div id='tab-wifi' class='hidden'>"
"<div class='card'>"
"<h2>WiFi Setup</h2>"
"<div id='wifi-scan-area'>"
"<button class='btn-secondary' onclick='scanWifi()' id='btn-scan'>Scan Networks</button>"
"<div id='scan-loading' style='display:none;text-align:center;padding:12px'><div class='loader'></div><p style='font-size:12px;color:#888;margin-top:8px'>Scanning...</p></div>"
"<div id='scan-results' class='scan-list'></div>"
"</div>"
"<input type='text' id='wifi-ssid' placeholder='Network Name (SSID)'>"
"<input type='password' id='wifi-pass' placeholder='Password'>"
"<button class='btn-primary' onclick='saveWifi()'>Connect</button>"
"</div></div>"

"<div id='tab-settings' class='hidden'>"

"<div class='card'>"
"<h2>Camera</h2>"
"<label style='font-size:12px;color:#888;display:block;margin-bottom:4px'>Resolution</label>"
"<select id='resolution'>"
"<option value='5'>QVGA 320x240</option>"
"<option value='8'>SVGA 800x600</option>"
"<option value='9'>HD 1280x720</option>"
"<option value='10'>UXGA 1600x1200</option>"
"</select>"
"<label style='font-size:12px;color:#888;display:block;margin-bottom:4px'>JPEG Quality (0=best, 63=worst)</label>"
"<input type='text' id='quality' placeholder='e.g. 8'>"
"</div>"

"<div class='card'>"
"<h2>Push Target</h2>"
"<label style='font-size:12px;color:#888;display:block;margin-bottom:4px'>Relay IP / Hostname</label>"
"<input type='text' id='wg-endpoint' placeholder='e.g. 16.170.253.170'>"
"</div>"

"<button class='btn-primary' onclick='saveSettings()'>Save & Reboot</button>"
"</div>"

"</div>"

"<script>"
"var previewActive=false;"
"function startPreview(){"
"if(previewActive)return;"
"document.getElementById('preview-box').innerHTML='<img src=\"/stream\" style=\"width:100%;border-radius:8px\" onerror=\"this.parentElement.innerHTML=\\'Preview unavailable\\'\"/>';"
"previewActive=true;}"
"function showTab(t){document.querySelectorAll('[id^=tab-]').forEach(e=>e.classList.add('hidden'));"
"document.querySelectorAll('.tab').forEach(e=>e.classList.remove('active'));"
"document.getElementById('tab-'+t).classList.remove('hidden');"
"document.querySelectorAll('.tab')[['status','wifi','settings'].indexOf(t)].classList.add('active');}"
"function scanWifi(){"
"document.getElementById('btn-scan').disabled=true;"
"document.getElementById('scan-loading').style.display='block';"
"document.getElementById('scan-results').innerHTML='';"
"function pollScan(){"
"fetch('/api/wifi/scan',{signal:AbortSignal.timeout(10000)})"
".then(r=>r.json()).then(d=>{"
"if(d.status==='scanning'){setTimeout(pollScan,500);return;}"
"document.getElementById('scan-loading').style.display='none';"
"document.getElementById('btn-scan').disabled=false;"
"let h='';"
"if(!d.networks||d.networks.length===0){h='<p style=color:#888;font-size:13px>No networks found</p>';}"
"d.networks.forEach(n=>{h+='<div class=scan-item onclick=\"document.getElementById(\\\"wifi-ssid\\\").value=\\''+n.ssid+'\\'\">'"
"+'<span>'+n.ssid+'</span><span class=rssi>'+n.rssi+'dBm</span></div>';});"
"document.getElementById('scan-results').innerHTML=h;"
"}).catch(e=>{"
"document.getElementById('scan-loading').style.display='none';"
"document.getElementById('btn-scan').disabled=false;"
"document.getElementById('scan-results').innerHTML='<p style=color:#f44336;font-size:13px>Scan failed</p>';"
"});}"
"pollScan();}"
"function saveWifi(){let d={ssid:document.getElementById('wifi-ssid').value,"
"password:document.getElementById('wifi-pass').value};"
"fetch('/api/wifi/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(d)})"
".then(r=>r.json()).then(d=>alert(d.success?'WiFi saved! Rebooting...':'Failed'));}"
"function saveSettings(){"
"let d={"
"resolution:parseInt(document.getElementById('resolution').value),"
"camera_quality:parseInt(document.getElementById('quality').value),"
"wg_endpoint:document.getElementById('wg-endpoint').value"
"};"
"fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(d)})"
".then(r=>r.json()).then(d=>{if(d.success){alert('Saved! Rebooting...');setTimeout(function(){fetch('/api/reboot',{method:'POST'})},500)}else{alert('Failed')}});}"
"function goLive(){fetch('/api/stream/start',{method:'POST'}).then(r=>r.json())"
".then(d=>{updateStatus();if(d.success){document.getElementById('btn-go-live').style.display='none';"
"document.getElementById('btn-stop').style.display='block';}"
"else{alert('Failed: '+(d.error||'unknown'));}});}"
"function stopLive(){fetch('/api/stream/stop',{method:'POST'}).then(r=>r.json())"
".then(d=>{document.getElementById('btn-go-live').style.display='block';"
"document.getElementById('btn-stop').style.display='none';updateStatus();});}"
"function updateStatus(){fetch('/api/status').then(r=>r.json()).then(d=>{"
"document.getElementById('wifi-status').innerHTML=d.wifi.connected?"
"'<span class=connected>Connected ('+d.wifi.ssid+')</span>':"
"'<span class=disconnected>Disconnected</span>';"
"document.getElementById('ip-addr').textContent=d.wifi.ip;"
"document.getElementById('relay-ip').textContent=d.settings.wg_endpoint||'--';"
"document.getElementById('stream-status').innerHTML=d.streaming?"
"'<span class=connected>PUSH</span>':'<span class=pending>Idle</span>';"
"document.getElementById('frame-age').innerHTML=d.frame_age_ms!=null?d.frame_age_ms+'ms':'--';"
"document.getElementById('uptime').textContent=Math.floor(d.uptime/3600)+'h '+Math.floor((d.uptime%3600)/60)+'m';"
"if(d.settings){"
"document.getElementById('resolution').value=d.settings.resolution;"
"document.getElementById('quality').value=d.settings.quality;"
"document.getElementById('wg-endpoint').value=d.settings.wg_endpoint||'';"
"}"
"if(d.streaming){document.getElementById('btn-go-live').style.display='none';"
"document.getElementById('btn-stop').style.display='block';}"
"else{document.getElementById('btn-go-live').style.display='block';"
"document.getElementById('btn-stop').style.display='none';}"
"}).catch(e=>console.error('Status error:',e));}"
"updateStatus();setInterval(updateStatus,5000);"
"</script></body></html>";

static const char LIVE_HTML[] = "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover'>"
"<title>Live · ESP32 Camera</title>"
"<style>"
"*{margin:0;padding:0;box-sizing:border-box}"
"html,body{width:100%;height:100dvh;overflow:hidden;background:#0f0f0f;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;color:#fff}"
".app{display:flex;flex-direction:column;height:100dvh;padding-top:env(safe-area-inset-top,0);padding-bottom:env(safe-area-inset-bottom,0)}"
".player-wrap{flex:1;display:flex;align-items:center;justify-content:center;padding:8px;min-height:0;background:#0f0f0f}"
".player{width:100%;max-width:1200px;max-height:100%;background:#000;border-radius:12px;overflow:hidden;position:relative;box-shadow:0 4px 60px rgba(0,0,0,0.5)}"
".player img{width:100%;height:100%;display:block;object-fit:contain;background:#000;max-height:80dvh}"
".controls{position:absolute;bottom:0;left:0;right:0;background:linear-gradient(transparent,rgba(0,0,0,0.8));padding:60px 12px 8px;opacity:0;transition:opacity 0.25s;pointer-events:none}"
".player:hover .controls,.player:active .controls,.controls.show{opacity:1;pointer-events:auto}"
".controls-row{display:flex;align-items:center;justify-content:space-between}"
".controls-left{display:flex;align-items:center;gap:10px}"
".live-badge{display:flex;align-items:center;gap:5px;background:#cc0000;padding:2px 8px 2px 6px;border-radius:3px;font-size:11px;font-weight:600;letter-spacing:0.4px;line-height:1.4}"
".live-badge .dot{width:5px;height:5px;border-radius:50%;background:#fff;animation:pulse 1.5s ease-in-out infinite}"
"@keyframes pulse{0%,100%{opacity:1}50%{opacity:0.3}}"
".ctrl-btn{background:rgba(255,255,255,0.1);backdrop-filter:blur(4px);-webkit-backdrop-filter:blur(4px);border:1px solid rgba(255,255,255,0.08);color:#fff;height:32px;border-radius:6px;cursor:pointer;font-size:12px;display:flex;align-items:center;justify-content:center;gap:5px;padding:0 10px;transition:background 0.15s;pointer-events:auto}"
".ctrl-btn:hover{background:rgba(255,255,255,0.2)}"
".ctrl-btn.full-icon{font-size:16px;width:36px;padding:0}"
".top-bar{position:absolute;top:0;left:0;right:0;padding:8px 10px;display:flex;align-items:center;justify-content:space-between;opacity:0;transition:opacity 0.25s;pointer-events:none;background:linear-gradient(rgba(0,0,0,0.7),transparent)}"
".player:hover .top-bar,.player:active .top-bar,.top-bar.show{opacity:1;pointer-events:auto}"
".top-bar .title{font-size:12px;font-weight:500;text-shadow:0 1px 3px rgba(0,0,0,0.8);white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:70%}"
".top-bar .close-btn{background:rgba(255,255,255,0.08);border:none;color:#fff;width:28px;height:28px;border-radius:6px;cursor:pointer;font-size:15px;display:flex;align-items:center;justify-content:center;transition:background 0.15s;pointer-events:auto}"
".top-bar .close-btn:hover{background:rgba(255,255,255,0.2)}"
".info-bar{padding:6px 12px;background:#0f0f0f;flex-shrink:0}"
".info-bar h1{font-size:14px;font-weight:500}"
".info-bar .meta{font-size:11px;color:#888;margin-top:1px}"
"@media(max-width:600px){"
".player-wrap{padding:4px}"
".player{border-radius:8px}"
".controls{padding:50px 8px 6px}"
".info-bar{padding:4px 10px}"
".info-bar h1{font-size:13px}"
"}"
"@media(orientation:landscape)and(max-height:500px){"
".player-wrap{padding:2px}"
".player{border-radius:4px}"
".top-bar{padding:4px 8px}"
".top-bar .title{font-size:10px}"
".info-bar{display:none}"
".controls{padding:40px 8px 4px}"
"}"
"</style></head><body>"
"<div class='app'>"
"<div class='player-wrap'>"
"<div class='player' id='player'>"
"<div class='top-bar' id='topBar'>"
"<span class='title'>ESP32 Live Stream</span>"
"<button class='close-btn' onclick='window.close()'>✕</button>"
"</div>"
"<img src='/stream' id='video' draggable='false'>"
"<div class='controls' id='controls'>"
"<div class='controls-row'>"
"<div class='controls-left'>"
"<span class='live-badge'><span class='dot'></span>LIVE</span>"
"</div>"
"<button class='ctrl-btn' onclick='toggleFull()'>⛶ Fullscreen</button>"
"</div>"
"</div>"
"</div>"
"</div>"
"<div class='info-bar'>"
"<h1>ESP32 Live Stream</h1>"
"<div class='meta'>XIAO ESP32S3 Sense</div>"
"</div>"
"</div>"
"<script>"
"var v=document.getElementById('video'),tc=document.getElementById('topBar'),cc=document.getElementById('controls');"
"v.onerror=function(){setTimeout(function(){v.src='/stream?'+Date.now()},2000)};"
"var tapTimer;"
"function onTap(){"
"clearTimeout(tapTimer);"
"if(tc.classList.contains('show')){tc.classList.remove('show');cc.classList.remove('show')}"
"else{tc.classList.add('show');cc.classList.add('show');tapTimer=setTimeout(function(){tc.classList.remove('show');cc.classList.remove('show')},3000)}"
"}"
"v.addEventListener('click',onTap);"
"function toggleFull(){"
"if(!document.fullscreenElement){"
"document.documentElement.requestFullscreen().catch(function(){})"
"}else{document.exitFullscreen()}"
"}"
"document.addEventListener('fullscreenchange',function(){"
"if(!document.fullscreenElement){"
"tc.classList.remove('show');cc.classList.remove('show')"
"}"
"});"
"</script></body></html>";

static esp_err_t live_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, LIVE_HTML, strlen(LIVE_HTML));
}

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, strlen(INDEX_HTML));
}

static esp_err_t status_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();

    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddBoolToObject(wifi, "connected", wifi_manager_is_connected());
    cJSON_AddStringToObject(wifi, "ssid", s_config.wifi_ssid);
    cJSON_AddStringToObject(wifi, "ip", wifi_manager_get_ip());
    cJSON_AddNumberToObject(wifi, "rssi", wifi_manager_get_rssi());

    cJSON_AddBoolToObject(root, "streaming", main_is_streaming());
    cJSON_AddNumberToObject(root, "frame_age_ms", 0);

    cJSON *settings = cJSON_AddObjectToObject(root, "settings");
    cJSON_AddNumberToObject(settings, "resolution", s_config.camera_resolution);
    cJSON_AddNumberToObject(settings, "quality", s_config.camera_quality);
    cJSON_AddStringToObject(settings, "title", s_config.stream_title);
    cJSON_AddStringToObject(settings, "wg_endpoint", s_config.wg_endpoint);

    uint64_t uptime_us = esp_timer_get_time();
    cJSON_AddNumberToObject(root, "uptime", (uint32_t)(uptime_us / 1000000));

    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);
    return res;
}

static esp_err_t wifi_scan_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    if (wifi_manager_is_scan_done()) {
        uint16_t ap_count = 32;
        wifi_ap_record_t *ap_records = calloc(ap_count, sizeof(wifi_ap_record_t));
        if (!ap_records) {
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }

        esp_err_t scan_err = wifi_manager_get_scan_results(ap_records, &ap_count);
        if (scan_err != ESP_OK) {
            free(ap_records);
            cJSON *root = cJSON_CreateObject();
            cJSON_AddStringToObject(root, "status", "no_results");
            cJSON_AddArrayToObject(root, "networks");
            char *json_str = cJSON_PrintUnformatted(root);
            cJSON_Delete(root);
            esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
            free(json_str);
            return res;
        }

        cJSON *root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "status", "done");
        cJSON *nets = cJSON_AddArrayToObject(root, "networks");

        for (int i = 0; i < ap_count; i++) {
            if (ap_records[i].ssid[0] == '\0') continue;
            cJSON *net = cJSON_CreateObject();
            cJSON_AddStringToObject(net, "ssid", (char *)ap_records[i].ssid);
            cJSON_AddNumberToObject(net, "rssi", ap_records[i].rssi);
            cJSON_AddStringToObject(net, "authmode",
                ap_records[i].authmode == WIFI_AUTH_OPEN ? "Open" :
                ap_records[i].authmode == WIFI_AUTH_WPA2_PSK ? "WPA2" : "Other");
            cJSON_AddItemToArray(nets, net);
        }
        free(ap_records);

        char *json_str = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);

        esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
        free(json_str);
        return res;
    }

    if (!wifi_manager_is_scanning()) {
        wifi_manager_start_scan();
    }

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "status", "scanning");
    cJSON_AddArrayToObject(root, "networks");
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);
    return res;
}

static esp_err_t wifi_save_handler(httpd_req_t *req)
{
    char buf[256];
    int ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (ret <= 0) return ESP_FAIL;
    buf[ret] = '\0';

    cJSON *json = cJSON_Parse(buf);
    if (!json) return ESP_FAIL;

    const cJSON *ssid = cJSON_GetObjectItem(json, "ssid");
    const cJSON *password = cJSON_GetObjectItem(json, "password");

    if (ssid && cJSON_IsString(ssid)) {
        strncpy(s_config.wifi_ssid, ssid->valuestring, NVS_MAX_STR_LEN - 1);
        strncpy(s_config.wifi_password, password ? password->valuestring : "", NVS_MAX_STR_LEN - 1);
        nvs_save_wifi(s_config.wifi_ssid, s_config.wifi_password);
    }
    cJSON_Delete(json);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "success", true);
    char *json_str = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);

    httpd_resp_set_type(req, "application/json");
    esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);

    ESP_LOGI(TAG, "WiFi saved, rebooting...");
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();

    return res;
}

static esp_err_t settings_handler(httpd_req_t *req)
{
    if (req->method == HTTP_GET) {
        cJSON *root = cJSON_CreateObject();
        cJSON_AddNumberToObject(root, "resolution", s_config.camera_resolution);
        cJSON_AddStringToObject(root, "title", s_config.stream_title);
        cJSON_AddStringToObject(root, "relay_ip", s_config.relay_ip);
        cJSON_AddNumberToObject(root, "relay_port", s_config.relay_port);

        char *json_str = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
        free(json_str);
        return res;
    }

    char buf[512];
    int ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (ret <= 0) return ESP_FAIL;
    buf[ret] = '\0';

    cJSON *json = cJSON_Parse(buf);
    if (!json) return ESP_FAIL;

    const cJSON *res = cJSON_GetObjectItem(json, "resolution");
    const cJSON *qual = cJSON_GetObjectItem(json, "camera_quality");
    const cJSON *title = cJSON_GetObjectItem(json, "title");
    const cJSON *relay_ip = cJSON_GetObjectItem(json, "relay_ip");
    const cJSON *relay_port = cJSON_GetObjectItem(json, "relay_port");
    if (res && cJSON_IsNumber(res)) {
        s_config.camera_resolution = res->valueint;
        sensor_t *s = esp_camera_sensor_get();
        if (s) s->set_framesize(s, (framesize_t)s_config.camera_resolution);
    }
    if (qual && cJSON_IsNumber(qual)) {
        s_config.camera_quality = qual->valueint;
        sensor_t *s = esp_camera_sensor_get();
        if (s) s->set_quality(s, s_config.camera_quality);
    }
    if (title && cJSON_IsString(title)) strncpy(s_config.stream_title, title->valuestring, 127);
    if (relay_ip && cJSON_IsString(relay_ip)) strncpy(s_config.relay_ip, relay_ip->valuestring, 63);
    if (relay_port && cJSON_IsNumber(relay_port)) s_config.relay_port = relay_port->valueint;
    const cJSON *wg_ep = cJSON_GetObjectItem(json, "wg_endpoint");
    if (wg_ep && cJSON_IsString(wg_ep)) strncpy(s_config.wg_endpoint, wg_ep->valuestring, 63);
    cJSON_Delete(json);

    nvs_save_stream_settings(s_config.camera_resolution, s_config.camera_quality, s_config.stream_title);
    nvs_save_relay_config(s_config.relay_ip, s_config.relay_port);
    nvs_save_push_endpoint(&s_config);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "success", true);
    char *json_str = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);

    httpd_resp_set_type(req, "application/json");
    esp_err_t res2 = httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);
    return res2;
}

static esp_err_t stream_start_handler(httpd_req_t *req)
{
    bool ok = camera_stream_push_start(s_config.wg_endpoint, 9000);
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "success", ok);
    if (!ok) cJSON_AddStringToObject(resp, "error", "Push start failed");
    char *json_str = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);
    return res;
}

static esp_err_t stream_stop_handler(httpd_req_t *req)
{
    camera_stream_push_stop();
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "success", true);
    char *json_str = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    esp_err_t res = httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);
    return res;
}

static esp_err_t reboot_handler(httpd_req_t *req)
{
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "success", true);
    char *json_str = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_send(req, json_str, strlen(json_str));
    free(json_str);
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
    return ESP_OK;
}

void web_server_init(const streamer_config_t *config)
{
    memcpy(&s_config, config, sizeof(streamer_config_t));
}

httpd_handle_t web_server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 14;
    config.stack_size = 8192;
    config.lru_purge_enable = true;
    config.max_open_sockets = 8;
    config.core_id = 0;

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return NULL;
    }

    httpd_uri_t uris[] = {
        { .uri = "/",              .method = HTTP_GET,    .handler = index_handler },
        { .uri = "/live",          .method = HTTP_GET,    .handler = live_handler },
        { .uri = "/api/status",    .method = HTTP_GET,    .handler = status_handler },
        { .uri = "/api/wifi/scan", .method = HTTP_GET,    .handler = wifi_scan_handler },
        { .uri = "/api/wifi/save", .method = HTTP_POST,   .handler = wifi_save_handler },
        { .uri = "/api/settings",  .method = HTTP_GET,    .handler = settings_handler },
        { .uri = "/api/settings",  .method = HTTP_POST,   .handler = settings_handler },
        { .uri = "/api/stream/start", .method = HTTP_POST,.handler = stream_start_handler },
        { .uri = "/api/stream/stop",  .method = HTTP_POST,.handler = stream_stop_handler },
        { .uri = "/api/reboot",       .method = HTTP_POST,.handler = reboot_handler },
    };

    for (int i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        uris[i].user_ctx = NULL;
        httpd_register_uri_handler(server, &uris[i]);
    }

    s_server = server;
    ESP_LOGI(TAG, "HTTP server on port %d", config.server_port);
    return server;
}

void web_server_stop(void)
{
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
    }
}
