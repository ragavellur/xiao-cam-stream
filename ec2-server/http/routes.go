package http

import (
	"fmt"
	"html/template"
	"io/fs"
	"net/http"
	"strings"
	"time"

	"github.com/ragavellur/xiao-cam-stream/server/config"
	"github.com/ragavellur/xiao-cam-stream/server/tcp"
	"github.com/ragavellur/xiao-cam-stream/server/ws"
)

var startTime = time.Now()

type TemplateData struct {
	DeviceID  string
	Devices   []*tcp.Device
	Config    *config.Config
	Uptime    string
}

func SetupRoutes(mux *http.ServeMux, hub *ws.Hub, registry *tcp.DeviceRegistry, cfg *config.Config, staticFS fs.FS, templateFS fs.FS) {
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/" {
			http.NotFound(w, r)
			return
		}
		serveViewerPage(w, r, registry, templateFS)
	})

	mux.HandleFunc("/admin", func(w http.ResponseWriter, r *http.Request) {
		serveAdminPage(w, r, hub, registry, cfg, templateFS)
	})

	mux.HandleFunc("/ws/stream/", func(w http.ResponseWriter, r *http.Request) {
		ws.HandleWebSocket(hub, w, r)
	})

	mux.HandleFunc("/api/status", HandleStatus(hub, registry))
	mux.HandleFunc("/api/devices", HandleDeviceList(registry, hub))

	mux.Handle("/static/", http.StripPrefix("/static/", http.FileServer(http.FS(staticFS))))

	mux.HandleFunc("/device/", func(w http.ResponseWriter, r *http.Request) {
		deviceID := strings.TrimPrefix(r.URL.Path, "/device/")
		if deviceID == "" {
			http.Redirect(w, r, "/", http.StatusFound)
			return
		}
		serveViewerPageForDevice(w, r, deviceID, registry, templateFS)
	})
}

func serveViewerPage(w http.ResponseWriter, r *http.Request, registry *tcp.DeviceRegistry, templateFS fs.FS) {
	devices := registry.List()
	tmpl, err := template.ParseFS(templateFS, "templates/viewer.html")
	if err != nil {
		http.Error(w, "template error", http.StatusInternalServerError)
		return
	}

	data := TemplateData{
		Devices: devices,
		Uptime:  time.Since(startTime).Round(time.Second).String(),
	}

	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	if err := tmpl.Execute(w, data); err != nil {
		fmt.Fprintf(w, "template error: %v", err)
	}
}

func serveViewerPageForDevice(w http.ResponseWriter, r *http.Request, deviceID string, registry *tcp.DeviceRegistry, templateFS fs.FS) {
	devices := registry.List()
	tmpl, err := template.ParseFS(templateFS, "templates/viewer.html")
	if err != nil {
		http.Error(w, "template error", http.StatusInternalServerError)
		return
	}

	data := TemplateData{
		DeviceID: deviceID,
		Devices:  devices,
		Uptime:   time.Since(startTime).Round(time.Second).String(),
	}

	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	if err := tmpl.Execute(w, data); err != nil {
		fmt.Fprintf(w, "template error: %v", err)
	}
}

func serveAdminPage(w http.ResponseWriter, r *http.Request, hub *ws.Hub, registry *tcp.DeviceRegistry, cfg *config.Config, templateFS fs.FS) {
	tmpl, err := template.ParseFS(templateFS, "templates/admin.html")
	if err != nil {
		http.Error(w, "template error", http.StatusInternalServerError)
		return
	}

	data := struct {
		Devices  []*tcp.Device
		Config   *config.Config
		Uptime   string
		Viewers  int
	}{
		Devices: registry.List(),
		Config:  cfg,
		Uptime:  time.Since(startTime).Round(time.Second).String(),
		Viewers: hub.TotalClients(),
	}

	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	if err := tmpl.Execute(w, data); err != nil {
		fmt.Fprintf(w, "template error: %v", err)
	}
}
