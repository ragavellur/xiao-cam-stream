package ws

import (
	"log"
	"sync"
)

type Hub struct {
	deviceClients map[string]map[*Client]bool
	register      chan *Client
	unregister    chan *Client
	broadcast     chan *BroadcastMessage
	mu            sync.RWMutex
}

type BroadcastMessage struct {
	DeviceID string
	FrameType byte
	Data     []byte
}

func NewHub() *Hub {
	return &Hub{
		deviceClients: make(map[string]map[*Client]bool),
		register:      make(chan *Client, 64),
		unregister:    make(chan *Client, 64),
		broadcast:     make(chan *BroadcastMessage, 256),
	}
}

func (h *Hub) Run() {
	for {
		select {
		case client := <-h.register:
			h.mu.Lock()
			if h.deviceClients[client.deviceID] == nil {
				h.deviceClients[client.deviceID] = make(map[*Client]bool)
			}
			h.deviceClients[client.deviceID][client] = true
			h.mu.Unlock()
			log.Printf("ws client registered for device %s (%d total)", client.deviceID, h.ClientCount(client.deviceID))

		case client := <-h.unregister:
			h.mu.Lock()
			if clients, ok := h.deviceClients[client.deviceID]; ok {
				if _, ok := clients[client]; ok {
					delete(clients, client)
					close(client.send)
					if len(clients) == 0 {
						delete(h.deviceClients, client.deviceID)
					}
				}
			}
			h.mu.Unlock()

		case msg := <-h.broadcast:
			h.mu.RLock()
			clients, ok := h.deviceClients[msg.DeviceID]
			if ok {
				for client := range clients {
					select {
					case client.send <- msg.Data:
					default:
						close(client.send)
						delete(clients, client)
					}
				}
			}
			h.mu.RUnlock()
		}
	}
}

func (h *Hub) BroadcastToDevice(deviceID string, frameType byte, data []byte) {
	msg := &BroadcastMessage{
		DeviceID:  deviceID,
		FrameType: frameType,
		Data:      data,
	}
	select {
	case h.broadcast <- msg:
	default:
	}
}

func (h *Hub) ClientCount(deviceID string) int {
	h.mu.RLock()
	defer h.mu.RUnlock()
	if clients, ok := h.deviceClients[deviceID]; ok {
		return len(clients)
	}
	return 0
}

func (h *Hub) TotalClients() int {
	h.mu.RLock()
	defer h.mu.RUnlock()
	total := 0
	for _, clients := range h.deviceClients {
		total += len(clients)
	}
	return total
}
