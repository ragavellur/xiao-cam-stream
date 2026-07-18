package mjpeg

import (
	"bufio"
	"fmt"
	"io"
	"log"
	"net/http"
	"strconv"
	"strings"
	"time"

	"github.com/ragavellur/xiao-cam-stream/server/tcp"
	"github.com/ragavellur/xiao-cam-stream/server/ws"
)

const (
	deviceID   = "xiao-esp32s3"
	deviceName = "XIAO ESP32S3"
	frameType  = 0x01
)

type Puller struct {
	streamURL string
	hub       *ws.Hub
	registry  *tcp.DeviceRegistry
}

func NewPuller(streamURL string, hub *ws.Hub, registry *tcp.DeviceRegistry) *Puller {
	return &Puller{
		streamURL: streamURL,
		hub:       hub,
		registry:  registry,
	}
}

func (p *Puller) Run() {
	for {
		p.pullStream()
		log.Printf("MJPEG stream disconnected, reconnecting in 3s...")
		time.Sleep(3 * time.Second)
	}
}

func (p *Puller) pullStream() {
	log.Printf("Connecting to MJPEG stream: %s", p.streamURL)

	client := &http.Client{
		Timeout: 0,
	}

	resp, err := client.Get(p.streamURL)
	if err != nil {
		log.Printf("MJPEG GET failed: %v", err)
		return
	}
	defer resp.Body.Close()

	if resp.StatusCode != 200 {
		log.Printf("MJPEG stream returned status %d", resp.StatusCode)
		return
	}

	contentType := resp.Header.Get("Content-Type")
	boundary := extractBoundary(contentType)
	if boundary == "" {
		log.Printf("No boundary found in Content-Type: %s", contentType)
		return
	}

	log.Printf("MJPEG stream connected (boundary=%s)", boundary)
	device := p.registry.Register(deviceID, deviceName)
	defer p.registry.MarkOffline(deviceID)

	reader := bufio.NewReader(resp.Body)
	delimiter := []byte("\r\n--" + boundary)

	for {
		partData, err := readMJPEGPart(reader, delimiter)
		if err != nil {
			if err != io.EOF {
				log.Printf("MJPEG read error: %v", err)
			}
			return
		}

		if len(partData) < 10 {
			continue
		}

		frame := &tcp.Frame{
			Type:      frameType,
			Timestamp: 0,
			Data:      partData,
		}
		device.UpdateFrame(frame)
		p.hub.BroadcastToDevice(deviceID, frameType, partData)
	}
}

func readMJPEGPart(reader *bufio.Reader, delimiter []byte) ([]byte, error) {
	// Skip until we find the boundary delimiter
	// The stream format is: \r\n--boundary\r\nContent-Type: image/jpeg\r\nContent-Length: N\r\n\r\n<jpeg>
	for {
		line, err := reader.ReadString('\n')
		if err != nil {
			return nil, err
		}

		line = strings.TrimRight(line, "\r\n")

		if strings.HasPrefix(line, "Content-Length:") {
			lengthStr := strings.TrimSpace(strings.TrimPrefix(line, "Content-Length:"))
			length, err := strconv.Atoi(lengthStr)
			if err != nil {
				continue
			}

			// Read the blank line after headers
			_, err = reader.ReadString('\n')
			if err != nil {
				return nil, err
			}

			// Read exactly 'length' bytes of JPEG data
			buf := make([]byte, length)
			_, err = io.ReadFull(reader, buf)
			if err != nil {
				return nil, fmt.Errorf("read JPEG payload: %w", err)
			}

			return buf, nil
		}
	}
}

func extractBoundary(contentType string) string {
	for _, part := range strings.Split(contentType, ";") {
		part = strings.TrimSpace(part)
		if strings.HasPrefix(part, "boundary=") {
			return strings.TrimPrefix(part, "boundary=")
		}
	}
	return ""
}
