# XCMV Binary Protocol Specification

## Overview

The XCMV (XIAO Camera Video) protocol is a lightweight binary protocol for streaming video and audio from ESP32 devices to a relay server over TCP.

## Transport

- **Protocol**: TCP
- **Default Port**: 9000
- **Byte Order**: Big-endian (network byte order)

## Handshake

When an ESP32 connects to the server, it must send a handshake before any frames.

### ESP32 → Server

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| 0 | 4 | Magic | `"XCMV"` (0x58434D56) |
| 4 | 1 | Version | Protocol version (currently `1`) |
| 5 | 16 | Device ID | Unique device identifier (UUID format, no dashes) |
| 21 | 32 | Device Name | Human-readable name (null-padded) |

**Total handshake size**: 53 bytes

### Server → ESP32

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| 0 | 4 | Magic | `"XCMV"` (0x58434D56) |
| 4 | 1 | Status | `0x00` = OK, `0x01` = Rejected |

**Total response size**: 5 bytes

## Frame Packet

After successful handshake, the ESP32 sends frame packets:

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| 0 | 1 | Type | `0x01` = Video (JPEG), `0x02` = Audio (PCM) |
| 1 | 4 | Timestamp | Milliseconds since connection (uint32, big-endian) |
| 5 | 4 | Size | Payload size in bytes (uint32, big-endian) |
| 9 | N | Payload | Frame data |

**Minimum frame size**: 9 bytes (empty payload)

## Frame Types

### 0x01 - Video

- **Payload**: JPEG-compressed image
- **Typical sizes**: 5-100 KB depending on resolution
- **Rate**: Configurable, 5-20 fps recommended

### 0x02 - Audio

- **Payload**: Raw PCM audio
- **Format**: 16-bit signed integer, mono, 16 kHz sample rate
- **Chunk size**: 2048 bytes (1024 samples = 64ms of audio)

## Server → Browser (WebSocket)

The server relays frames to browsers over WebSocket:

- **Message type**: Binary
- **Format**: Same as TCP frame but without the 9-byte header
  - First byte: frame type (0x01 or 0x02)
  - Remaining bytes: payload

## Timing

- Audio chunks are sent immediately when available (every ~64ms)
- Video frames are sent as soon as captured
- No interleaving guarantee - audio and video arrive independently
- Browser should handle out-of-order delivery

## Connection Lifecycle

```
ESP32                          Server
  |                               |
  |--- TCP Connect -------------->|
  |--- Handshake ---------------->|
  |<-- Handshake Response --------|
  |                               |
  |--- Video Frame (0x01) ------->|
  |--- Audio Frame (0x02) ------->|
  |--- Video Frame (0x01) ------->|
  |--- Audio Frame (0x02) ------->|
  |     ...                       |
  |                               |
  |--- TCP Disconnect ----------->|  (or server times out)
```

## Error Handling

- If handshake fails, server closes connection
- If frame parse fails, server closes connection
- ESP32 should reconnect with exponential backoff (2s → 60s max)
- Server marks device offline after `DEVICE_TIMEOUT` seconds without frames

## Device ID

The device ID is a 16-byte UUID generated from the ESP32's MAC address:
- Format: `XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX` (stored without dashes as 32 hex chars)
- Generated once on first boot, stored in NVS
- Used to identify the device across reconnections
