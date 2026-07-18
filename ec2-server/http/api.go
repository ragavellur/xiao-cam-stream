package http

import (
	"encoding/json"
	"net/http"
	"time"

	"github.com/ragavellur/xiao-cam-stream/server/tcp"
	"github.com/ragavellur/xiao-cam-stream/server/ws"
)

type StatusResponse struct {
	Devices      int    `json:"devices"`
	Viewers      int    `json:"viewers"`
	Uptime       string `json:"uptime"`
	FramesServed int64  `json:"frames_served"`
}

type DeviceInfo struct {
	ID        string `json:"id"`
	Name      string `json:"name"`
	Connected bool   `json:"connected"`
	LastFrame string `json:"last_frame"`
	FPS       int    `json:"fps"`
}

func HandleStatus(hub *ws.Hub, registry *tcp.DeviceRegistry) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		devices := registry.List()
		connected := 0
		for _, d := range devices {
			if d.IsConnected() {
				connected++
			}
		}

		resp := StatusResponse{
			Devices: connected,
			Viewers: hub.TotalClients(),
			Uptime:  time.Since(startTime).Round(time.Second).String(),
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(resp)
	}
}

func HandleDeviceList(registry *tcp.DeviceRegistry, hub *ws.Hub) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		path := r.URL.Path
		if path != "/api/devices" {
			parts := splitPath(path)
			if len(parts) >= 3 {
				handleDeviceDetail(w, registry, parts[2], hub)
				return
			}
		}

		devices := registry.List()
		result := make([]DeviceInfo, 0, len(devices))
		for _, d := range devices {
			lastFrame := d.GetLastFrameAt()
			info := DeviceInfo{
				ID:        d.ID,
				Name:      d.GetName(),
				Connected: d.IsConnected(),
				LastFrame: lastFrame.Format(time.RFC3339),
				FPS:       0,
			}
			if d.IsConnected() && !lastFrame.IsZero() {
				elapsed := time.Since(lastFrame).Seconds()
				if elapsed > 0 && elapsed < 60 {
					info.FPS = hub.ClientCount(d.ID)
				}
			}
			result = append(result, info)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(result)
	}
}

func handleDeviceDetail(w http.ResponseWriter, registry *tcp.DeviceRegistry, deviceID string, hub *ws.Hub) {
	dev := registry.Get(deviceID)
	if dev == nil {
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusNotFound)
		json.NewEncoder(w).Encode(map[string]string{"error": "device not found"})
		return
	}

	info := DeviceInfo{
		ID:        dev.ID,
		Name:      dev.GetName(),
		Connected: dev.IsConnected(),
		LastFrame: dev.GetLastFrameAt().Format(time.RFC3339),
		FPS:       hub.ClientCount(deviceID),
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(info)
}

func splitPath(path string) []string {
	var parts []string
	for _, p := range splitBySlash(path) {
		if p != "" {
			parts = append(parts, p)
		}
	}
	return parts
}

func splitBySlash(s string) []string {
	var result []string
	start := 0
	for i := 0; i < len(s); i++ {
		if s[i] == '/' {
			result = append(result, s[start:i])
			start = i + 1
		}
	}
	result = append(result, s[start:])
	return result
}
