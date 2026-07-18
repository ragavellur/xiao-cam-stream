package tcp

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"log"
)

var (
	ErrInvalidMagic   = errors.New("invalid magic bytes")
	ErrInvalidVersion = errors.New("unsupported protocol version")
)

const (
	MagicBytes = "XCMV"
	Version    = 1
	FrameVideo = 0x01
	FrameAudio = 0x02
)

type Frame struct {
	Type      byte
	Timestamp uint32
	Data      []byte
}

func ReadHandshake(r io.Reader) (deviceID string, deviceName string, err error) {
	magic := make([]byte, 4)
	if _, err := io.ReadFull(r, magic); err != nil {
		return "", "", fmt.Errorf("read magic: %w", err)
	}
	if string(magic) != MagicBytes {
		return "", "", ErrInvalidMagic
	}

	version := make([]byte, 1)
	if _, err := io.ReadFull(r, version); err != nil {
		return "", "", fmt.Errorf("read version: %w", err)
	}
	if version[0] != Version {
		return "", "", ErrInvalidVersion
	}

	deviceIDBytes := make([]byte, 16)
	if _, err := io.ReadFull(r, deviceIDBytes); err != nil {
		return "", "", fmt.Errorf("read device_id: %w", err)
	}

	deviceNameBytes := make([]byte, 32)
	if _, err := io.ReadFull(r, deviceNameBytes); err != nil {
		return "", "", fmt.Errorf("read device_name: %w", err)
	}

	deviceID = trimNulls(string(deviceIDBytes))
	deviceName = trimNulls(string(deviceNameBytes))

	if deviceID == "" {
		return "", "", errors.New("empty device_id")
	}

	return deviceID, deviceName, nil
}

func WriteHandshakeResponse(w io.Writer, status byte) error {
	resp := make([]byte, 5)
	copy(resp[:4], MagicBytes)
	resp[4] = status
	_, err := w.Write(resp)
	return err
}

func ReadFrame(r io.Reader) (*Frame, error) {
	typeByte := make([]byte, 1)
	if _, err := io.ReadFull(r, typeByte); err != nil {
		return nil, fmt.Errorf("read frame type: %w", err)
	}

	tsBytes := make([]byte, 4)
	if _, err := io.ReadFull(r, tsBytes); err != nil {
		return nil, fmt.Errorf("read timestamp (got type=0x%02X): %w", typeByte[0], err)
	}
	timestamp := binary.LittleEndian.Uint32(tsBytes)

	sizeBytes := make([]byte, 4)
	if _, err := io.ReadFull(r, sizeBytes); err != nil {
		return nil, fmt.Errorf("read size (type=0x%02X ts=%d): %w", typeByte[0], timestamp, err)
	}
	size := binary.LittleEndian.Uint32(sizeBytes)

	log.Printf("frame from device: type=0x%02X size=%d ts=%d",
		typeByte[0], size, timestamp)

	if size > 10*1024*1024 {
		return nil, fmt.Errorf("frame too large: %d bytes", size)
	}

	data := make([]byte, size)
	if _, err := io.ReadFull(r, data); err != nil {
		return nil, fmt.Errorf("read payload (size=%d, type=0x%02X): %w", size, typeByte[0], err)
	}

	return &Frame{
		Type:      typeByte[0],
		Timestamp: timestamp,
		Data:      data,
	}, nil
}

func trimNulls(s string) string {
	for i := 0; i < len(s); i++ {
		if s[i] == 0 {
			return s[:i]
		}
	}
	return s
}
