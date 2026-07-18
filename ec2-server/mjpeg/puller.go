package mjpeg

import (
	"bufio"
	"fmt"
	"io"
	"log"
	"net/http"
	"strconv"
	"strings"
	"sync"
	"time"

	"github.com/ragavellur/xiao-cam-stream/server/tcp"
	"github.com/ragavellur/xiao-cam-stream/server/ws"
)

const (
	deviceID   = "xiao-esp32s3"
	deviceName = "XIAO ESP32S3"
	videoFrame = 0x01
	audioFrame = 0x02
)

type Puller struct {
	streamURL string
	audioURL  string
	hub       *ws.Hub
	registry  *tcp.DeviceRegistry
}

func NewPuller(streamURL string, audioURL string, hub *ws.Hub, registry *tcp.DeviceRegistry) *Puller {
	return &Puller{
		streamURL: streamURL,
		audioURL:  audioURL,
		hub:       hub,
		registry:  registry,
	}
}

func (p *Puller) Run() {
	var wg sync.WaitGroup

	wg.Add(2)
	go func() {
		defer wg.Done()
		for {
			p.pullVideoStream()
			log.Printf("Video stream disconnected, reconnecting in 3s...")
			time.Sleep(3 * time.Second)
		}
	}()
	go func() {
		defer wg.Done()
		for {
			p.pullAudioStream()
			log.Printf("Audio stream disconnected, reconnecting in 3s...")
			time.Sleep(3 * time.Second)
		}
	}()

	wg.Wait()
}

func (p *Puller) pullVideoStream() {
	log.Printf("Connecting to video stream: %s", p.streamURL)

	client := &http.Client{Timeout: 0}
	resp, err := client.Get(p.streamURL)
	if err != nil {
		log.Printf("Video GET failed: %v", err)
		return
	}
	defer resp.Body.Close()

	if resp.StatusCode != 200 {
		log.Printf("Video stream returned status %d", resp.StatusCode)
		return
	}

	contentType := resp.Header.Get("Content-Type")
	boundary := extractBoundary(contentType)
	if boundary == "" {
		log.Printf("No boundary found in Content-Type: %s", contentType)
		return
	}

	log.Printf("Video stream connected (boundary=%s)", boundary)
	device := p.registry.Register(deviceID, deviceName)
	defer p.registry.MarkOffline(deviceID)

	reader := bufio.NewReader(resp.Body)
	delimiter := []byte("\r\n--" + boundary)

	for {
		partData, err := readMJPEGPart(reader, delimiter)
		if err != nil {
			if err != io.EOF {
				log.Printf("Video read error: %v", err)
			}
			return
		}

		if len(partData) < 10 {
			continue
		}

		frame := &tcp.Frame{
			Type:      videoFrame,
			Timestamp: 0,
			Data:      partData,
		}
		device.UpdateFrame(frame)
		p.hub.BroadcastToDevice(deviceID, videoFrame, partData)
	}
}

func (p *Puller) pullAudioStream() {
	log.Printf("Connecting to audio stream: %s", p.audioURL)

	client := &http.Client{Timeout: 0}
	resp, err := client.Get(p.audioURL)
	if err != nil {
		log.Printf("Audio GET failed: %v", err)
		return
	}
	defer resp.Body.Close()

	if resp.StatusCode != 200 {
		log.Printf("Audio stream returned status %d", resp.StatusCode)
		return
	}

	log.Printf("Audio stream connected")
	reader := bufio.NewReader(resp.Body)

	for {
		partData, err := readAudioPart(reader)
		if err != nil {
			if err != io.EOF {
				log.Printf("Audio read error: %v", err)
			}
			return
		}

		if len(partData) < 10 {
			continue
		}

		p.hub.BroadcastToDevice(deviceID, audioFrame, partData)
	}
}

func readMJPEGPart(reader *bufio.Reader, delimiter []byte) ([]byte, error) {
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

			_, err = reader.ReadString('\n')
			if err != nil {
				return nil, err
			}

			buf := make([]byte, length)
			_, err = io.ReadFull(reader, buf)
			if err != nil {
				return nil, fmt.Errorf("read JPEG payload: %w", err)
			}

			return buf, nil
		}
	}
}

func readAudioPart(reader *bufio.Reader) ([]byte, error) {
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

			_, err = reader.ReadString('\n')
			if err != nil {
				return nil, err
			}

			buf := make([]byte, length)
			_, err = io.ReadFull(reader, buf)
			if err != nil {
				return nil, fmt.Errorf("read audio payload: %w", err)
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
