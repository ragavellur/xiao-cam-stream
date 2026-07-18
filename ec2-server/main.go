package main

import (
	"context"
	"fmt"
	"io/fs"
	"log"
	"net/http"
	"os"
	"os/signal"
	"syscall"
	"time"

	"github.com/ragavellur/xiao-cam-stream/server/config"
	httpd "github.com/ragavellur/xiao-cam-stream/server/http"
	"github.com/ragavellur/xiao-cam-stream/server/tcp"
	"github.com/ragavellur/xiao-cam-stream/server/web"
	"github.com/ragavellur/xiao-cam-stream/server/ws"
)

func main() {
	log.SetFlags(log.LstdFlags | log.Lshortfile)
	log.Println("Starting XIAO CAM Stream Server...")

	cfg := config.Load()

	hub := ws.NewHub()
	go hub.Run()

	registry := tcp.NewDeviceRegistry()

	tcpServer := tcp.NewServer(registry, hub)
	if err := tcpServer.Listen(cfg.TCPPort); err != nil {
		log.Fatalf("Failed to start TCP server: %v", err)
	}
	go tcpServer.Accept()

	go func() {
		ticker := time.NewTicker(5 * time.Second)
		defer ticker.Stop()
		for range ticker.C {
			registry.CheckTimeouts(cfg.DeviceTimeout)
		}
	}()

	staticFS, err := fs.Sub(web.StaticFS, "static")
	if err != nil {
		log.Fatalf("Failed to get static FS: %v", err)
	}

	mux := http.NewServeMux()
	httpd.SetupRoutes(mux, hub, registry, cfg, staticFS, web.TemplatesFS)

	handler := httpd.RecoveryMiddleware(
		httpd.LoggingMiddleware(
			httpd.CORSMiddleware(mux),
		),
	)

	httpServer := &http.Server{
		Addr:    fmt.Sprintf(":%d", cfg.HTTPPort),
		Handler: handler,
	}

	go func() {
		log.Printf("HTTP server listening on port %d", cfg.HTTPPort)
		if err := httpServer.ListenAndServe(); err != nil && err != http.ErrServerClosed {
			log.Fatalf("HTTP server error: %v", err)
		}
	}()

	fmt.Println("Server running. Press Ctrl+C to stop.")

	quit := make(chan os.Signal, 1)
	signal.Notify(quit, syscall.SIGINT, syscall.SIGTERM)
	<-quit

	log.Println("Shutting down...")

	tcpServer.Shutdown()

	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	if err := httpServer.Shutdown(ctx); err != nil {
		log.Printf("HTTP shutdown error: %v", err)
	}

	log.Println("Server stopped.")
}
