package tcp

import (
	"fmt"
	"log"
	"net"
	"sync"
	"time"

	"github.com/ragavellur/xiao-cam-stream/server/ws"
)

type Server struct {
	registry *DeviceRegistry
	hub      *ws.Hub
	listener net.Listener
	wg       sync.WaitGroup
}

func NewServer(registry *DeviceRegistry, hub *ws.Hub) *Server {
	return &Server{
		registry: registry,
		hub:      hub,
	}
}

func (s *Server) Listen(port int) error {
	addr := fmt.Sprintf(":%d", port)
	ln, err := net.Listen("tcp", addr)
	if err != nil {
		return fmt.Errorf("listen on %s: %w", addr, err)
	}
	s.listener = ln
	log.Printf("TCP server listening on port %d", port)
	return nil
}

func (s *Server) Accept() {
	for {
		conn, err := s.listener.Accept()
		if err != nil {
			if opErr, ok := err.(*net.OpError); ok && opErr.Err.Error() == "use of closed network connection" {
				return
			}
			log.Printf("accept error: %v", err)
			continue
		}
		s.wg.Add(1)
		go s.handleConn(conn)
	}
}

func (s *Server) handleConn(conn net.Conn) {
	defer s.wg.Done()
	defer conn.Close()

	remoteAddr := conn.RemoteAddr().String()
	log.Printf("TCP connection from %s", remoteAddr)

	deviceID, deviceName, err := ReadHandshake(conn)
	if err != nil {
		log.Printf("handshake failed from %s: %v", remoteAddr, err)
		WriteHandshakeResponse(conn, 0x01)
		return
	}

	if err := WriteHandshakeResponse(conn, 0x00); err != nil {
		log.Printf("write handshake response failed: %v", err)
		return
	}

	device := s.registry.Register(deviceID, deviceName)
	log.Printf("device registered: %s (%s) from %s", deviceID, deviceName, remoteAddr)

	for {
		conn.SetReadDeadline(time.Now().Add(60 * time.Second))
		frame, err := ReadFrame(conn)
		if err != nil {
			if netErr, ok := err.(net.Error); ok && netErr.Timeout() {
				log.Printf("frame read timeout from %s (no data for 60s)", deviceID)
				continue
			}
			log.Printf("frame read error from %s: %v", deviceID, err)
			break
		}
		device.UpdateFrame(frame)
		s.hub.BroadcastToDevice(deviceID, frame.Type, frame.Data)
	}

	s.registry.MarkOffline(deviceID)
	log.Printf("device disconnected: %s", deviceID)
}

func (s *Server) Shutdown() {
	if s.listener != nil {
		s.listener.Close()
	}
	s.wg.Wait()
}
