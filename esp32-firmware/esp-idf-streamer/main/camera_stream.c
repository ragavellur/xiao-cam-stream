#include "camera_stream.h"
#include "esp_camera.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>

static const char *TAG = "camera_stream";

#define PART_BOUNDARY "123456789000000000000987654321"
#define RAW_STREAM_PORT 81

static const char *STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char *STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static bool s_camera_initialized = false;
static volatile bool s_streaming = false;
static char s_push_ip[64];
static uint16_t s_push_port;
static volatile bool s_push_enabled = false;
static void camera_stream_push_to_relay(void *arg);

static void raw_stream_client(void *arg)
{
    int fd = (int)(intptr_t)arg;
    int flag = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    char buf[256];

    const char *resp =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: multipart/x-mixed-replace;boundary=" PART_BOUNDARY "\r\n"
        "Cache-Control: no-cache\r\n"
        "Access-Control-Allow-Origin: *\r\n\r\n";
    send(fd, resp, strlen(resp), 0);

    while (s_streaming) {
        camera_fb_t *fb = esp_camera_fb_get();
        if (!fb) {
            ESP_LOGE(TAG, "raw stream capture failed");
            break;
        }
        int blen = snprintf(buf, sizeof(buf), STREAM_BOUNDARY);
        send(fd, buf, blen, 0);
        blen = snprintf(buf, sizeof(buf), STREAM_PART, fb->len);
        send(fd, buf, blen, 0);
        send(fd, (const char *)fb->buf, fb->len, 0);
        esp_camera_fb_return(fb);
        vTaskDelay(pdMS_TO_TICKS(33));
    }

    shutdown(fd, 0);
    close(fd);
    vTaskDelete(NULL);
}

static void raw_stream_server(void *arg)
{
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        ESP_LOGE(TAG, "raw socket failed");
        vTaskDelete(NULL);
        return;
    }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(RAW_STREAM_PORT),
    };
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "raw bind failed");
        close(srv);
        vTaskDelete(NULL);
        return;
    }
    listen(srv, 3);
    ESP_LOGI(TAG, "Raw MJPEG server on port %d", RAW_STREAM_PORT);

    s_streaming = true;
    while (s_streaming) {
        struct sockaddr_in peer;
        socklen_t plen = sizeof(peer);
        int cl = accept(srv, (struct sockaddr *)&peer, &plen);
        if (cl < 0) break;
        ESP_LOGI(TAG, "raw client from %s", inet_ntoa(peer.sin_addr));
        xTaskCreatePinnedToCore(raw_stream_client, "rawmjpeg", 3072, (void *)(intptr_t)cl, 5, NULL, 1);
    }
    close(srv);
    vTaskDelete(NULL);
}

static esp_err_t stream_handler(httpd_req_t *req)
{
    if (!s_camera_initialized) return ESP_FAIL;
    camera_fb_t *fb = NULL;
    esp_err_t res = ESP_OK;
    char part_buf[64];

    res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
    if (res != ESP_OK) return res;
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    s_streaming = true;
    while (s_streaming) {
        fb = esp_camera_fb_get();
        if (!fb) { res = ESP_FAIL; break; }
        size_t hlen = snprintf(part_buf, 64, STREAM_PART, fb->len);
        res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
        if (res == ESP_OK) res = httpd_resp_send_chunk(req, part_buf, hlen);
        if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
        esp_camera_fb_return(fb);
        if (res != ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(33));
    }
    s_streaming = false;
    return res;
}

static esp_err_t capture_handler(httpd_req_t *req)
{
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) { httpd_resp_send_500(req); return ESP_FAIL; }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    return res;
}

bool camera_stream_init(uint16_t resolution, uint8_t quality)
{
    if (s_camera_initialized) return true;
    camera_config_t config = {
        .ledc_channel = LEDC_CHANNEL_0,
        .ledc_timer   = LEDC_TIMER_0,
        .pin_d0=15,.pin_d1=17,.pin_d2=18,.pin_d3=16,.pin_d4=14,.pin_d5=12,.pin_d6=11,.pin_d7=48,
        .pin_xclk=10,.pin_pclk=13,.pin_vsync=38,.pin_href=47,.pin_sccb_sda=40,.pin_sccb_scl=39,
        .pin_pwdn=-1,.pin_reset=-1,.xclk_freq_hz=24000000,.pixel_format=PIXFORMAT_JPEG,
        .frame_size=(framesize_t)resolution,.jpeg_quality=quality,.fb_count=3,
        .fb_location=CAMERA_FB_IN_PSRAM,.grab_mode=CAMERA_GRAB_WHEN_EMPTY,
    };
    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) { ESP_LOGE(TAG, "Camera init failed: 0x%x", err); return false; }
    sensor_t *s = esp_camera_sensor_get();
    if (s) { s->set_vflip(s, 1); s->set_hmirror(s, 1); s->set_brightness(s, 2); s->set_saturation(s, 0); s->set_contrast(s, 1); }
    s_camera_initialized = true;
    ESP_LOGI(TAG, "Camera init OK: res=%d, quality=%d", resolution, quality);
    return true;
}

bool camera_stream_start(httpd_handle_t server)
{
    if (!s_camera_initialized) { ESP_LOGE(TAG, "Camera not initialized"); return false; }
    static const httpd_uri_t stream_uri = {
        .uri="/stream",.method=HTTP_GET,.handler=stream_handler,.user_ctx=NULL,
    };
    httpd_register_uri_handler(server, &stream_uri);
    static const httpd_uri_t capture_uri = {
        .uri="/capture",.method=HTTP_GET,.handler=capture_handler,.user_ctx=NULL,
    };
    httpd_register_uri_handler(server, &capture_uri);
    // Initialize push target before starting the push task
    strncpy(s_push_ip, "16.170.253.170", sizeof(s_push_ip) - 1);
    s_push_port = 9000;

    xTaskCreatePinnedToCore(raw_stream_server, "rawsrv", 3072, NULL, 5, NULL, 1);
    ESP_LOGI(TAG, "Stream endpoints registered (pull-only mode)");
    return true;
}

static void camera_stream_push_to_relay(void *arg)
{
    ESP_LOGI(TAG, "Push task started");

    while (1) {
        struct sockaddr_in dest_addr = {
            .sin_addr.s_addr = inet_addr(s_push_ip),
            .sin_family = AF_INET,
            .sin_port = htons(s_push_port),
        };
        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
        if (sock < 0) {
            ESP_LOGE(TAG, "socket create errno %d", errno);
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        int keepalive = 1;
        setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &keepalive, sizeof(keepalive));
        int idle = 10;
        setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
        int intvl = 5;
        setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
        int cnt = 3;
        setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
        int nodelay = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

        struct timeval snd_timeout = { .tv_sec = 5, .tv_usec = 0 };
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &snd_timeout, sizeof(snd_timeout));

        // Make socket non-blocking for connect timeout
        int flags = fcntl(sock, F_GETFL, 0);
        fcntl(sock, F_SETFL, flags | O_NONBLOCK);

        ESP_LOGI(TAG, "Connecting to %s:%d", s_push_ip, s_push_port);

        int err = connect(sock, (struct sockaddr *)&dest_addr, sizeof(dest_addr));
        if (err != 0 && errno != EINPROGRESS) {
            ESP_LOGE(TAG, "connect failed errno %d", errno);
            close(sock);
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        // Wait for connect to complete with timeout
        fd_set writefds;
        FD_ZERO(&writefds);
        FD_SET(sock, &writefds);
        struct timeval tv = { .tv_sec = 10, .tv_usec = 0 };
        int sret = select(sock + 1, NULL, &writefds, NULL, &tv);
        if (sret <= 0) {
            ESP_LOGE(TAG, "connect timeout/error (%d)", sret);
            close(sock);
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        // Check if connect actually succeeded
        int so_error = 0;
        socklen_t len = sizeof(so_error);
        if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0 || so_error != 0) {
            ESP_LOGE(TAG, "connect failed so_error %d", so_error);
            close(sock);
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        // Restore blocking mode
        fcntl(sock, F_SETFL, flags);

        ESP_LOGI(TAG, "Connected to EC2 TCP relay!");

        int fail_count = 0;
        TickType_t conn_start = xTaskGetTickCount();

        while (fail_count < 3) {
            // Check connection health with poll() - detects RST/FIN from server
            struct pollfd pfd = { .fd = sock, .events = POLLOUT | POLLERR | POLLHUP };
            int pret = poll(&pfd, 1, 5000);
            if (pret <= 0) {
                ESP_LOGE(TAG, "poll timeout/error (%d), connection dead", pret);
                fail_count = 3;
                break;
            }
            if (pfd.revents & (POLLERR | POLLHUP)) {
                ESP_LOGE(TAG, "poll: connection error/hup (revents=0x%x)", pfd.revents);
                fail_count = 3;
                break;
            }

            // Peek for incoming RST/FIN from server (peer closed connection)
            char peek_buf[1];
            int peek_ret = recv(sock, peek_buf, 1, MSG_PEEK | MSG_DONTWAIT);
            if (peek_ret == 0) {
                ESP_LOGW(TAG, "recv peek: peer closed (FIN)");
                fail_count = 3;
                break;
            } else if (peek_ret < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                ESP_LOGE(TAG, "recv peek errno %d", errno);
                fail_count = 3;
                break;
            }

            camera_fb_t *fb = esp_camera_fb_get();
            if (!fb) { vTaskDelay(pdMS_TO_TICKS(33)); continue; }

            int to_write = fb->len;
            int written = 0;
            while (written < to_write) {
                int out = send(sock, fb->buf + written, to_write - written, 0);
                if (out < 0) {
                    ESP_LOGE(TAG, "send errno %d", errno);
                    fail_count = 3;
                    break;
                }
                written += out;
            }

            // Check for async socket errors (RST received from server)
            int so_error = 0;
            socklen_t len = sizeof(so_error);
            if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &so_error, &len) == 0 && so_error != 0) {
                ESP_LOGE(TAG, "SO_ERROR: %d (%s)", so_error, strerror(so_error));
                fail_count = 3;
                break;
            }

            esp_camera_fb_return(fb);

            if (written == to_write) {
                fail_count = 0;
            } else {
                fail_count++;
            }

            // Force periodic reconnect every 30 seconds to avoid stuck dead connections
            if (xTaskGetTickCount() - conn_start > pdMS_TO_TICKS(30000)) {
                ESP_LOGW(TAG, "Connection lifetime 30s reached, forcing reconnect");
                fail_count = 3;
                break;
            }

            vTaskDelay(pdMS_TO_TICKS(50));
        }

        if (sock >= 0) {
            shutdown(sock, 0);
            close(sock);
        }
        ESP_LOGW(TAG, "reconnecting in 5s");
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

bool camera_stream_push_start(const char *relay_ip, uint16_t relay_port)
{
    if (!s_camera_initialized) return false;
    strncpy(s_push_ip, relay_ip, sizeof(s_push_ip) - 1);
    s_push_port = relay_port;
    s_push_enabled = true;
    ESP_LOGI(TAG, "Push enabled -> %s:%d", s_push_ip, s_push_port);
    return true;
}

bool camera_stream_push_stop(void)
{
    s_push_enabled = false;
    ESP_LOGI(TAG, "Push disabled");
    return true;
}

bool camera_stream_push_is_active(void) { return s_push_enabled; }

bool camera_stream_stop(void) { s_streaming = false; return true; }
bool camera_stream_is_active(void) { return s_streaming; }
