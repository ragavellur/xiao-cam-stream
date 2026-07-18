# XIAO ESP32S3 Sense Live Streaming System

Live video + audio streaming from a XIAO ESP32S3 Sense board to a web browser via an EC2 relay server.

```
ESP32 (Camera + Mic) --TCP--> EC2 Go Server --WebSocket--> Browser
```

## Architecture

- **ESP32 Firmware**: Arduino-based, captures OV3660 JPEG frames + PDM mic audio, streams via TCP
- **EC2 Server**: Go server receives TCP stream, relays to browsers via WebSocket
- **Web Viewer**: YouTube-style dark theme player with full-screen support

## Quick Start

### ESP32 Firmware

1. Install Arduino IDE + ESP32 board package (Espressif)
2. Select board: **XIAO ESP32S3 Sense**
3. Set PSRAM: **OPI PSRAM**, Partition: **Huge APP (3MB No OTA/1MB SPIFFS)**
4. Open `esp32-firmware/xiao_cam/xiao_cam.ino`
5. Upload to board
6. On first boot, connect to `XIAO-Setup` WiFi AP
7. Open `192.168.4.1` to configure WiFi + streaming server

### EC2 Server

```bash
cd ec2-server
go build -o xiao-cam-stream .
./xiao-cam-stream
```

Server runs on port 8080 (HTTP) and 9000 (TCP for ESP32).

### EC2 Deployment

```bash
# On EC2 instance (Ubuntu 22.04)
sudo bash deploy/setup-ec2.sh
# Edit /etc/xiao-cam/stream.env with your config
sudo systemctl start xiao-cam
```

## Configuration

### ESP32 (via captive portal)
- WiFi SSID & Password
- Stream Server IP/Port (default: stream1.vellur.in:9000)
- Camera resolution (QQVGA to XGA)
- Frame rate (5-20 fps)

### EC2 Server (environment variables)
| Variable | Default | Description |
|----------|---------|-------------|
| `TCP_PORT` | 9000 | TCP port for ESP32 connections |
| `HTTP_PORT` | 8080 | HTTP port for web interface |
| `MAX_VIEWERS` | 50 | Max browser viewers per device |
| `FRAME_BUFFER` | 30 | Recent frames to keep |
| `DEVICE_TIMEOUT` | 10 | Seconds before marking device offline |

## Binary Protocol

ESP32 → Server over TCP:

```
Handshake: [magic "XCMV"][version][device_id(16)][device_name(32)]
Frame:     [type: 0x01=video, 0x02=audio][timestamp(4)][size(4)][payload(N)]
```

See [docs/protocol.md](docs/protocol.md) for full specification.

## Tech Stack

| Component | Technology |
|-----------|-----------|
| ESP32 Firmware | Arduino (ESP32 Core 3.x) |
| Camera | OV3660 via DVP, JPEG hardware compression |
| Microphone | Onboard PDM digital mic, I2S |
| ESP32 → Server | TCP (binary protocol) |
| EC2 Server | Go + gorilla/websocket |
| Server → Browser | WebSocket |
| HTTPS | Caddy + Let's Encrypt |

## License

MIT
