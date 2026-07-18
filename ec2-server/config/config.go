package config

import (
	"os"
	"strconv"
)

type Config struct {
	TCPPort       int
	HTTPPort      int
	MaxViewers    int
	FrameBuffer   int
	DeviceTimeout int
	StreamURL     string
	AudioURL      string
}

func Load() *Config {
	cfg := &Config{
		TCPPort:       getEnvInt("TCP_PORT", 9000),
		HTTPPort:      getEnvInt("HTTP_PORT", 8080),
		MaxViewers:    getEnvInt("MAX_VIEWERS", 50),
		FrameBuffer:   getEnvInt("FRAME_BUFFER", 30),
		DeviceTimeout: getEnvInt("DEVICE_TIMEOUT", 10),
		StreamURL:     getEnvString("STREAM_URL", "http://192.168.200.196/stream"),
		AudioURL:      getEnvString("AUDIO_URL", "http://192.168.200.196:82/audio"),
	}
	return cfg
}

func getEnvInt(key string, defaultVal int) int {
	val := os.Getenv(key)
	if val == "" {
		return defaultVal
	}
	n, err := strconv.Atoi(val)
	if err != nil {
		return defaultVal
	}
	return n
}

func getEnvString(key string, defaultVal string) string {
	val := os.Getenv(key)
	if val == "" {
		return defaultVal
	}
	return val
}
