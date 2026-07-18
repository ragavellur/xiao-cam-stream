package tcp

import (
	"sync"
	"time"
)

type Device struct {
	ID          string
	Name        string
	Connected   bool
	LastFrameAt time.Time
	LastVideo   []byte
	LastVideoTS uint32
	mu          sync.RWMutex
}

func (d *Device) UpdateFrame(frame *Frame) {
	d.mu.Lock()
	defer d.mu.Unlock()
	d.LastFrameAt = time.Now()
	if frame.Type == FrameVideo {
		d.LastVideo = frame.Data
		d.LastVideoTS = frame.Timestamp
	}
}

func (d *Device) GetLastVideo() ([]byte, uint32) {
	d.mu.RLock()
	defer d.mu.RUnlock()
	return d.LastVideo, d.LastVideoTS
}

func (d *Device) SetConnected(connected bool) {
	d.mu.Lock()
	defer d.mu.Unlock()
	d.Connected = connected
	if connected {
		d.LastFrameAt = time.Now()
	}
}

func (d *Device) IsConnected() bool {
	d.mu.RLock()
	defer d.mu.RUnlock()
	return d.Connected
}

func (d *Device) GetName() string {
	d.mu.RLock()
	defer d.mu.RUnlock()
	return d.Name
}

func (d *Device) GetLastFrameAt() time.Time {
	d.mu.RLock()
	defer d.mu.RUnlock()
	return d.LastFrameAt
}

type DeviceRegistry struct {
	devices map[string]*Device
	mu      sync.RWMutex
}

func NewDeviceRegistry() *DeviceRegistry {
	return &DeviceRegistry{
		devices: make(map[string]*Device),
	}
}

func (r *DeviceRegistry) Register(id, name string) *Device {
	r.mu.Lock()
	defer r.mu.Unlock()

	if dev, ok := r.devices[id]; ok {
		dev.mu.Lock()
		dev.Name = name
		dev.Connected = true
		dev.LastFrameAt = time.Now()
		dev.mu.Unlock()
		return dev
	}

	dev := &Device{
		ID:          id,
		Name:        name,
		Connected:   true,
		LastFrameAt: time.Now(),
	}
	r.devices[id] = dev
	return dev
}

func (r *DeviceRegistry) Get(id string) *Device {
	r.mu.RLock()
	defer r.mu.RUnlock()
	return r.devices[id]
}

func (r *DeviceRegistry) List() []*Device {
	r.mu.RLock()
	defer r.mu.RUnlock()
	result := make([]*Device, 0, len(r.devices))
	for _, dev := range r.devices {
		result = append(result, dev)
	}
	return result
}

func (r *DeviceRegistry) MarkOffline(id string) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if dev, ok := r.devices[id]; ok {
		dev.SetConnected(false)
	}
}

func (r *DeviceRegistry) CheckTimeouts(timeoutSec int) {
	r.mu.RLock()
	defer r.mu.RUnlock()
	timeout := time.Duration(timeoutSec) * time.Second
	for _, dev := range r.devices {
		if dev.IsConnected() && time.Since(dev.GetLastFrameAt()) > timeout {
			dev.SetConnected(false)
		}
	}
}

func (r *DeviceRegistry) TotalViewers() int {
	return 0
}
