#include "web_server.h"
#include <WebServer.h>
#include <Preferences.h>
#include "esp_log.h"
#include "esp_timer.h"
#include <Arduino.h>
#include <WiFi.h>
#include "camera_handler.h"
#include "audio_handler.h"
#include "stream_client.h"
#include "stream_pipeline.h"
#include "config_manager.h"
#include "wifi_manager.h"

static const char* TAG = "WEB";
static WebServer server(80);
static DeviceConfig currentConfig;
static bool isApMode = false;
static bool streamActive = false;
static bool (*startStreamFn)() = nullptr;
static void (*stopStreamFn)() = nullptr;

static const char CONFIG_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>XIAO Cam Setup</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;background:#0f172a;color:#e2e8f0;min-height:100vh;padding:20px}
.container{max-width:520px;margin:0 auto}
h1{font-size:1.5rem;text-align:center;margin-bottom:6px;color:#38bdf8}
.subtitle{text-align:center;color:#94a3b8;font-size:0.85rem;margin-bottom:20px}
.card{background:#1e293b;border-radius:12px;padding:20px;margin-bottom:16px;border:1px solid #334155}
.card h2{font-size:1.1rem;margin-bottom:14px;color:#7dd3fc;border-bottom:1px solid #334155;padding-bottom:8px}
label{display:block;font-size:0.85rem;color:#94a3b8;margin-bottom:4px;margin-top:10px}
input[type="text"],input[type="password"],input[type="number"],select{width:100%;padding:10px 12px;background:#0f172a;border:1px solid #475569;border-radius:8px;color:#e2e8f0;font-size:0.9rem;outline:none;transition:border-color .2s}
input:focus,select:focus{border-color:#38bdf8}
select{cursor:pointer;appearance:none;background-image:url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='12' height='12' fill='%2394a3b8'%3E%3Cpath d='M6 8L1 3h10z'/%3E%3C/svg%3E");background-repeat:no-repeat;background-position:right 12px center}
.row{display:flex;gap:10px}
.row>div{flex:1}
.btn{display:block;width:100%;padding:12px;background:#2563eb;border:none;border-radius:8px;color:#fff;font-size:1rem;cursor:pointer;font-weight:600;margin-top:16px;transition:background .2s}
.btn:hover{background:#1d4ed8}
.btn:active{background:#1e40af}
.btn-scan{background:#059669;margin-top:10px;padding:8px;font-size:0.85rem}
.btn-scan:hover{background:#047857}
.net-list{max-height:140px;overflow-y:auto;margin-top:8px}
.net-item{display:flex;justify-content:space-between;align-items:center;padding:8px 10px;background:#0f172a;border-radius:6px;margin-bottom:4px;cursor:pointer;border:1px solid transparent;transition:border-color .15s}
.net-item:hover{border-color:#38bdf8}
.net-item .name{font-weight:500}.net-item .rssi{color:#94a3b8;font-size:0.8rem}
.locked::before{content:"🔒 ";font-size:0.75rem}
#status-bar{text-align:center;padding:10px;background:#1e293b;border-radius:8px;margin-bottom:16px;font-size:0.85rem;color:#94a3b8;display:none}
#status-bar.show{display:block}
</style>
</head>
<body>
<div class="container">
<h1>&#x1f4f7; XIAO Cam Setup</h1>
<p class="subtitle">Connect your camera to WiFi</p>
<div id="status-bar"></div>
<div class="card">
<h2>WiFi Network</h2>
<button class="btn btn-scan" onclick="scanWifi()">&#x1f50d; Scan Networks</button>
<div id="net-list" class="net-list"></div>
<label for="ssid">SSID</label>
<input type="text" id="ssid" placeholder="Network name" value="%SSID%">
<label for="pass">Password</label>
<input type="password" id="pass" placeholder="WiFi password" value="%PASS%">
</div>
<div class="card">
<h2>Stream Server</h2>
<label for="server">Server Address</label>
<input type="text" id="server" value="%SERVER%">
<label for="port">Port</label>
<input type="number" id="port" value="%PORT%">
</div>
<div class="card">
<h2>Camera Settings</h2>
<label for="res">Resolution</label>
<select id="res">
<option value="0"%RES_QQVGA>QQVGA (160x120)</option>
<option value="8"%RES_QVGA>QVGA (320x240)</option>
<option value="10"%RES_VGA>VGA (640x480)</option>
<option value="12"%RES_SVGA>SVGA (800x600)</option>
<option value="13"%RES_XGA>XGA (1024x768)</option>
</select>
<label for="fps">Frame Rate</label>
<select id="fps">
<option value="5"%FPS_5>5 FPS</option>
<option value="10"%FPS_10>10 FPS</option>
<option value="15"%FPS_15>15 FPS</option>
<option value="20"%FPS_20>20 FPS</option>
</select>
<label for="name">Device Name</label>
<input type="text" id="name" value="%NAME%">
</div>
<button class="btn" onclick="saveConfig()">&#x1f504; Save &amp; Reboot</button>
</div>
<script>
function scanWifi(){
var b=document.getElementById('status-bar');
b.className='show';b.textContent='Scanning...';
fetch('/scan').then(r=>r.json()).then(d=>{
b.className='';var h='';
d.forEach(function(n){
h+='<div class="net-item" onclick="selectNet(\''+n.ssid+'\')">';
h+='<span class="name'+(n.enc?' locked':'')+'">'+n.ssid+'</span>';
h+='<span class="rssi">'+n.rssi+' dBm</span></div>';
});
document.getElementById('net-list').innerHTML=h;
b.textContent='Found '+d.length+' networks';
b.className='show';
}).catch(function(){b.textContent='Scan failed';b.className='show';});
}
function selectNet(s){document.getElementById('ssid').value=s;}
function saveConfig(){
var b=document.getElementById('status-bar');
var d={
wifi_ssid:document.getElementById('ssid').value,
wifi_pass:document.getElementById('pass').value,
stream_server:document.getElementById('server').value,
stream_port:parseInt(document.getElementById('port').value),
camera_res:parseInt(document.getElementById('res').value),
fps_target:parseInt(document.getElementById('fps').value),
device_name:document.getElementById('name').value
};
b.className='show';b.textContent='Saving...';
fetch('/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(d)})
.then(r=>r.json()).then(r=>{
b.textContent='Saved! Rebooting...';
setTimeout(function(){},3000);
}).catch(function(){b.textContent='Error saving config';});
}
</script>
</body></html>
)rawliteral";

static const char STATUS_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>XIAO Cam Status</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;background:#0f172a;color:#e2e8f0;min-height:100vh;padding:20px}
.container{max-width:520px;margin:0 auto}
h1{font-size:1.5rem;text-align:center;margin-bottom:6px;color:#38bdf8}
.subtitle{text-align:center;color:#94a3b8;font-size:0.85rem;margin-bottom:20px}
.card{background:#1e293b;border-radius:12px;padding:20px;margin-bottom:16px;border:1px solid #334155}
.card h2{font-size:1.1rem;margin-bottom:14px;color:#7dd3fc;border-bottom:1px solid #334155;padding-bottom:8px}
.stat{display:flex;justify-content:space-between;padding:8px 0;border-bottom:1px solid #1e293b}
.stat:last-child{border-bottom:none}
.stat .label{color:#94a3b8;font-size:0.85rem}
.stat .value{font-weight:500;font-size:0.9rem}
.status-dot{display:inline-block;width:8px;height:8px;border-radius:50%;margin-right:6px}
.dot-green{background:#22c55e}.dot-red{background:#ef4444}.dot-yellow{background:#eab308}
.btn{display:block;width:100%;padding:12px;border:none;border-radius:8px;color:#fff;font-size:0.95rem;cursor:pointer;font-weight:600;text-decoration:none;text-align:center;margin-bottom:10px;transition:background .2s}
.btn-blue{background:#2563eb}.btn-blue:hover{background:#1d4ed8}
.btn-green{background:#16a34a}.btn-green:hover{background:#15803d}
.btn-red{background:#dc2626}.btn-red:hover{background:#b91c1c}
.btn-orange{background:#ea580c}.btn-orange:hover{background:#c2410c}
.btn:disabled{opacity:0.5;cursor:not-allowed}
#status-bar{text-align:center;padding:10px;background:#1e293b;border-radius:8px;margin-bottom:16px;font-size:0.85rem;color:#94a3b8;display:none}
#status-bar.show{display:block}
</style>
</head>
<body>
<div class="container">
<h1>&#x1f4f7; XIAO Cam</h1>
<p class="subtitle">Device Status</p>
<div id="status-bar"></div>
<div class="card">
<h2>Network</h2>
<div class="stat"><span class="label">WiFi</span><span class="value">%WIFI_SSID%</span></div>
<div class="stat"><span class="label">IP Address</span><span class="value">%IP_ADDR%</span></div>
<div class="stat"><span class="label">Signal</span><span class="value">%RSSI% dBm</span></div>
</div>
<div class="card">
<h2>Stream</h2>
<div class="stat"><span class="label">Server</span><span class="value">%STREAM_SRV%:%STREAM_PORT%</span></div>
<div class="stat"><span class="label">Status</span><span class="value" id="streamStatus">%STREAM_STATUS%</span></div>
<div class="stat"><span class="label">Resolution</span><span class="value">%RESOLUTION%</span></div>
<div class="stat"><span class="label">Frame Rate</span><span class="value">%FPS% FPS</span></div>
</div>
<div class="card">
<h2>System</h2>
<div class="stat"><span class="label">Device Name</span><span class="value">%DEVICE_NAME%</span></div>
<div class="stat"><span class="label">Uptime</span><span class="value">%UPTIME%</span></div>
<div class="stat"><span class="label">Free Heap</span><span class="value">%HEAP% bytes</span></div>
</div>
<button class="btn btn-green" id="goLiveBtn" onclick="toggleStream()">&#x1f534; Go Live</button>
<a href="/config" class="btn btn-blue">&#x2699; Configure</a>
<a href="/reboot" class="btn btn-red">&#x1f504; Reboot</a>
</div>
<script>
var isLive=%STREAM_LIVE%;
function updateBtn(){
var b=document.getElementById('goLiveBtn');
if(isLive){b.textContent='&#x23f9; Offline';b.className='btn btn-red';}
else{b.textContent='&#x1f534; Go Live';b.className='btn btn-green';}
}
function toggleStream(){
var bar=document.getElementById('status-bar');
bar.className='show';bar.textContent=isLive?'Stopping stream...':'Starting stream...';
var ep=isLive?'/stream/stop':'/stream/start';
fetch(ep).then(function(r){return r.json()}).then(function(d){
isLive=d.streaming;updateBtn();
bar.textContent=isLive?'Stream is LIVE':'Stream stopped';
setTimeout(function(){bar.className=''},2000);
}).catch(function(){bar.textContent='Error';bar.className='show';});
}
updateBtn();
setInterval(function(){
fetch('/api/status').then(function(r){return r.json()}).then(function(d){
document.getElementById('streamStatus').innerHTML=d.stream_connected?
'<span class="status-dot dot-green"></span>Connected':
'<span class="status-dot dot-red"></span>Disconnected';
});},3000);
</script>
</body></html>
)rawliteral";

static const char* getResolutionName(uint8_t res) {
    switch (res) {
        case 0:  return "QQVGA (160x120)";
        case 4:  return "QCIF (176x144)";
        case 8:  return "QVGA (320x240)";
        case 9:  return "CIF (400x296)";
        case 10: return "VGA (640x480)";
        case 11: return "SVGA (800x600)";
        case 12: return "XGA (1024x768)";
        case 13: return "SXGA (1280x1024)";
        case 14: return "UXGA (1600x1200)";
        default: return "Unknown";
    }
}

static String formatUptime(unsigned long ms) {
    unsigned long secs = ms / 1000;
    unsigned long mins = secs / 60;
    unsigned long hrs = mins / 60;
    secs %= 60;
    mins %= 60;
    char buf[32];
    snprintf(buf, sizeof(buf), "%luh %lum %lus", hrs, mins, secs);
    return String(buf);
}

static String processConfigPage() {
    String page = CONFIG_PAGE;

    page.replace("%SSID%", String(currentConfig.wifi_ssid));
    page.replace("%PASS%", String(currentConfig.wifi_pass));
    page.replace("%SERVER%", String(currentConfig.stream_server));
    page.replace("%PORT%", String(currentConfig.stream_port));
    page.replace("%NAME%", String(currentConfig.device_name));

    page.replace("%RES_QQVGA%", currentConfig.camera_res == 0 ? " selected" : "");
    page.replace("%RES_QVGA%", currentConfig.camera_res == 8 ? " selected" : "");
    page.replace("%RES_VGA%", currentConfig.camera_res == 10 ? " selected" : "");
    page.replace("%RES_SVGA%", currentConfig.camera_res == 12 ? " selected" : "");
    page.replace("%RES_XGA%", currentConfig.camera_res == 13 ? " selected" : "");

    page.replace("%FPS_5%", currentConfig.fps_target == 5 ? " selected" : "");
    page.replace("%FPS_10%", currentConfig.fps_target == 10 ? " selected" : "");
    page.replace("%FPS_15%", currentConfig.fps_target == 15 ? " selected" : "");
    page.replace("%FPS_20%", currentConfig.fps_target == 20 ? " selected" : "");

    return page;
}

static String processStatusPage() {
    String page = STATUS_PAGE;

    page.replace("%WIFI_SSID%", String(currentConfig.wifi_ssid));
    page.replace("%IP_ADDR%", WiFi.localIP().toString());
    page.replace("%RSSI%", String(WiFi.RSSI()));
    page.replace("%STREAM_SRV%", String(currentConfig.stream_server));
    page.replace("%STREAM_PORT%", String(currentConfig.stream_port));

    if (streamIsConnected()) {
        page.replace("%STREAM_STATUS%", "<span class='status-dot dot-green'></span>Connected");
    } else {
        page.replace("%STREAM_STATUS%", "<span class='status-dot dot-red'></span>Disconnected");
    }

    page.replace("%STREAM_LIVE%", streamActive ? "true" : "false");

    page.replace("%RESOLUTION%", String(getResolutionName(currentConfig.camera_res)));
    page.replace("%FPS%", String(currentConfig.fps_target));
    page.replace("%DEVICE_NAME%", String(currentConfig.device_name));
    page.replace("%UPTIME%", formatUptime(millis()));
    page.replace("%HEAP%", String(ESP.getFreeHeap()));

    return page;
}

static void handleRoot() {
    if (isApMode) {
        String page = processConfigPage();
        server.send(200, "text/html", page);
    } else {
        String page = processStatusPage();
        server.send(200, "text/html", page);
    }
}

static void handleConfigGet() {
    String page = processConfigPage();
    server.send(200, "text/html", page);
}

static void handleConfigPost() {
    if (server.hasArg("plain")) {
        String body = server.arg("plain");

        int ssidStart = body.indexOf("\"wifi_ssid\"");
        int passStart = body.indexOf("\"wifi_pass\"");
        int srvStart = body.indexOf("\"stream_server\"");
        int portStart = body.indexOf("\"stream_port\"");
        int resStart = body.indexOf("\"camera_res\"");
        int fpsStart = body.indexOf("\"fps_target\"");
        int nameStart = body.indexOf("\"device_name\"");

        if (ssidStart >= 0) {
            int s = body.indexOf("\"", ssidStart + 12) + 1;
            int e = body.indexOf("\"", s);
            if (e > s) strncpy(currentConfig.wifi_ssid, body.substring(s, e).c_str(), 63);
        }
        if (passStart >= 0) {
            int s = body.indexOf("\"", passStart + 12) + 1;
            int e = body.indexOf("\"", s);
            if (e > s) strncpy(currentConfig.wifi_pass, body.substring(s, e).c_str(), 63);
        }
        if (srvStart >= 0) {
            int s = body.indexOf("\"", srvStart + 15) + 1;
            int e = body.indexOf("\"", s);
            if (e > s) strncpy(currentConfig.stream_server, body.substring(s, e).c_str(), 63);
        }
        if (portStart >= 0) {
            int s = body.indexOf(":", portStart) + 1;
            while (s < (int)body.length() && (body[s] == ' ')) s++;
            int e = s;
            while (e < (int)body.length() && body[e] >= '0' && body[e] <= '9') e++;
            if (e > s) currentConfig.stream_port = (uint16_t)body.substring(s, e).toInt();
        }
        if (resStart >= 0) {
            int s = body.indexOf(":", resStart) + 1;
            while (s < (int)body.length() && (body[s] == ' ')) s++;
            int e = s;
            while (e < (int)body.length() && body[e] >= '0' && body[e] <= '9') e++;
            if (e > s) currentConfig.camera_res = (uint8_t)body.substring(s, e).toInt();
        }
        if (fpsStart >= 0) {
            int s = body.indexOf(":", fpsStart) + 1;
            while (s < (int)body.length() && (body[s] == ' ')) s++;
            int e = s;
            while (e < (int)body.length() && body[e] >= '0' && body[e] <= '9') e++;
            if (e > s) currentConfig.fps_target = (uint8_t)body.substring(s, e).toInt();
        }
        if (nameStart >= 0) {
            int s = body.indexOf("\"", nameStart + 13) + 1;
            int e = body.indexOf("\"", s);
            if (e > s) strncpy(currentConfig.device_name, body.substring(s, e).c_str(), 31);
        }

        currentConfig.configured = (strlen(currentConfig.wifi_ssid) > 0);
        configSave(&currentConfig);

        server.send(200, "application/json", "{\"status\":\"ok\",\"reboot\":true}");

        delay(1000);
        ESP.restart();
    } else {
        server.send(400, "application/json", "{\"error\":\"no body\"}");
    }
}

static void handleScan() {
    wifiStartScan();
    String results = wifiGetScanResults();
    server.send(200, "application/json", results);
}

static void handleApiStatus() {
    String json = "{";
    json += "\"device_name\":\"" + String(currentConfig.device_name) + "\",";
    json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
    json += "\"wifi_ssid\":\"" + String(currentConfig.wifi_ssid) + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI()) + ",";
    json += "\"stream_server\":\"" + String(currentConfig.stream_server) + "\",";
    json += "\"stream_port\":" + String(currentConfig.stream_port) + ",";
    json += "\"stream_connected\":" + String(streamIsConnected() ? "true" : "false") + ",";
    json += "\"resolution\":\"" + String(getResolutionName(currentConfig.camera_res)) + "\",";
    json += "\"fps\":" + String(currentConfig.fps_target) + ",";
    json += "\"queue_depth\":" + String(pipelineDepth()) + ",";
    json += "\"frames_dropped\":" + String(pipelineDropped()) + ",";
    json += "\"uptime_ms\":" + String(millis()) + ",";
    json += "\"free_heap\":" + String(ESP.getFreeHeap());
    json += "}";
    server.send(200, "application/json", json);
}

static void handleReboot() {
    server.send(200, "text/html",
        "<html><body style='background:#0f172a;color:#e2e8f0;font-family:sans-serif;text-align:center;padding:40px'>"
        "<h2 style='color:#38bdf8'>Rebooting...</h2>"
        "<p>This page will reload in 5 seconds.</p>"
        "<script>setTimeout(function(){location.reload()},5000)</script>"
        "</body></html>");
    delay(500);
    ESP.restart();
}

static void handleStreamStart() {
    if (streamActive) {
        server.send(200, "application/json", "{\"streaming\":true}");
        return;
    }
    if (startStreamFn && startStreamFn()) {
        streamActive = true;
        ESP_LOGI(TAG, "Stream started via web UI");
        server.send(200, "application/json", "{\"streaming\":true}");
    } else {
        server.send(500, "application/json", "{\"streaming\":false,\"error\":\"failed to start\"}");
    }
}

static void handleStreamStop() {
    if (!streamActive) {
        server.send(200, "application/json", "{\"streaming\":false}");
        return;
    }
    if (stopStreamFn) {
        stopStreamFn();
        streamActive = false;
        ESP_LOGI(TAG, "Stream stopped via web UI");
    }
    server.send(200, "application/json", "{\"streaming\":false}");
}

static void handleNotFound() {
    if (isApMode) {
        String page = processConfigPage();
        server.send(200, "text/html", page);
    } else {
        server.send(302, "text/plain", "");
        server.sendHeader("Location", "/");
    }
}

void webServerStart(const DeviceConfig* config, bool (*startFn)(), void (*stopFn)()) {
    memcpy(&currentConfig, config, sizeof(DeviceConfig));
    isApMode = !currentConfig.configured;
    startStreamFn = startFn;
    stopStreamFn = stopFn;

    server.on("/", HTTP_GET, handleRoot);
    server.on("/config", HTTP_GET, handleConfigGet);
    server.on("/config", HTTP_POST, handleConfigPost);
    server.on("/scan", HTTP_GET, handleScan);
    server.on("/api/status", HTTP_GET, handleApiStatus);
    server.on("/reboot", HTTP_GET, handleReboot);
    server.on("/stream/start", HTTP_GET, handleStreamStart);
    server.on("/stream/stop", HTTP_GET, handleStreamStop);
    server.onNotFound(handleNotFound);

    server.enableCORS(true);
    server.begin();
    ESP_LOGI(TAG, "Web server started on port 80 (AP mode: %s)", isApMode ? "yes" : "no");
}

void webServerStop() {
    server.stop();
    ESP_LOGI(TAG, "Web server stopped");
}

void webServerHandleClient() {
    server.handleClient();
}
