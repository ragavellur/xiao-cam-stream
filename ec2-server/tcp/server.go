package tcp

import (
	"bytes"
	"fmt"
	"io"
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

	peek := make([]byte, 4)
	n, _ := io.ReadFull(conn, peek)
	if n < 4 {
		log.Printf("connection from %s closed before probe", remoteAddr)
		return
	}

	if string(peek) == MagicBytes {
		s.handleXCMVConn(conn, remoteAddr, peek)
	} else {
		s.handleRawJPEGConn(conn, remoteAddr, peek)
	}
}

func (s *Server) handleXCMVConn(conn net.Conn, remoteAddr string, peek []byte) {
	r := io.MultiReader(bytes.NewReader(peek), conn)

	deviceID, deviceName, err := ReadHandshake(r)
	if err != nil {
		log.Printf("XCMV handshake failed from %s: %v", remoteAddr, err)
		WriteHandshakeResponse(conn, 0x01)
		return
	}

	if err := WriteHandshakeResponse(conn, 0x00); err != nil {
		log.Printf("write handshake response failed: %v", err)
		return
	}

	device := s.registry.Register(deviceID, deviceName)
	log.Printf("XCMV device registered: %s (%s) from %s", deviceID, deviceName, remoteAddr)

	for {
		conn.SetReadDeadline(time.Now().Add(60 * time.Second))
		frame, err := ReadFrame(r)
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

func (s *Server) handleRawJPEGConn(conn net.Conn, remoteAddr string, peek []byte) {
	deviceID := "xiao-esp32s3"
	device := s.registry.Register(deviceID, "XIAO ESP32S3")
	log.Printf("raw JPEG device connected: %s from %s", deviceID, remoteAddr)

	buf := make([]byte, 0, 256*1024)
	buf = append(buf, peek...)

	const (
		jpegSOI = 0xD8
		jpegEOI = 0xD9
		jpegMARK = 0xFF
	)

	for {
		conn.SetReadDeadline(time.Now().Add(30 * time.Second))
		chunk := make([]byte, 32*1024)
		n, err := conn.Read(chunk)
		if n > 0 {
			buf = append(buf, chunk[:n]...)
		}
		if err != nil {
			if netErr, ok := err.(net.Error); ok && netErr.Timeout() {
				log.Printf("raw JPEG timeout from %s", deviceID)
				continue
			}
			log.Printf("raw JPEG read error from %s: %v", deviceID, err)
			break
		}

		for {
			soiIdx := -1
			for i := 0; i < len(buf)-1; i++ {
				if buf[i] == jpegMARK && buf[i+1] == jpegSOI {
					soiIdx = i
					break
				}
			}
			if soiIdx < 0 {
				buf = buf[len(buf):]
				buf = buf[:0]
				break
			}

			if soiIdx > 0 {
				buf = buf[soiIdx:]
			}

			eoiIdx := -1
			for i := 2; i < len(buf)-1; i++ {
				if buf[i] == jpegMARK && buf[i+1] == jpegEOI {
					eoiIdx = i + 2
					break
				}
			}
			if eoiIdx < 0 {
				break
			}

			frameData := make([]byte, eoiIdx)
			copy(frameData, buf[:eoiIdx])
			buf = buf[eoiIdx:]

			frame := &Frame{
				Type:      FrameVideo,
				Timestamp: 0,
				Data:      frameData,
			}
			device.UpdateFrame(frame)
			s.hub.BroadcastToDevice(deviceID, frame.Type, frame.Data)
		}
	}

	s.registry.MarkOffline(deviceID)
	log.Printf("raw JPEG device disconnected: %s", deviceID)
}

func (s *Server) Shutdown() {
	if s.listener != nil {
		s.listener.Close()
	}
	s.wg.Wait()
}
