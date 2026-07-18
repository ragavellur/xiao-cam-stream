(() => {
    let ws = null;
    let audioCtx = null;
    let audioGain = null;
    let audioQueue = [];
    let audioPlaying = false;
    let nextPlayTime = 0;
    let videoImg = null;
    let prevUrl = null;
    let frameCount = 0;
    let lastFpsTime = Date.now();
    let currentFps = 0;
    let isMuted = false;
    let volume = 0.75;
    let isPlaying = true;
    let reconnectAttempts = 0;
    let reconnectTimer = null;

    document.addEventListener('DOMContentLoaded', () => {
        videoImg = document.getElementById('videoStream');
        const selector = document.getElementById('deviceSelector');
        const playPauseBtn = document.getElementById('playPauseBtn');
        const muteBtn = document.getElementById('muteBtn');
        const volumeSlider = document.getElementById('volumeSlider');
        const fullscreenBtn = document.getElementById('fullscreenBtn');
        const settingsBtn = document.getElementById('settingsBtn');

        if (selector) {
            selector.addEventListener('change', (e) => {
                if (e.target.value) {
                    window.location.href = '/device/' + e.target.value;
                }
            });
        }

        if (playPauseBtn) {
            playPauseBtn.addEventListener('click', togglePlayPause);
        }

        if (muteBtn) {
            muteBtn.addEventListener('click', toggleMute);
        }

        if (volumeSlider) {
            volumeSlider.addEventListener('input', (e) => {
                volume = e.target.value / 100;
                if (audioGain) {
                    audioGain.gain.value = isMuted ? 0 : volume;
                }
            });
        }

        if (fullscreenBtn) {
            fullscreenBtn.addEventListener('click', toggleFullscreen);
        }

        if (settingsBtn) {
            settingsBtn.addEventListener('click', () => {
                // Settings placeholder
            });
        }

        if (typeof deviceId !== 'undefined' && deviceId) {
            connectWebSocket(deviceId);
        }
    });

    function connectWebSocket(id) {
        if (ws) {
            ws.close();
        }

        const protocol = location.protocol === 'https:' ? 'wss:' : 'ws:';
        const url = `${protocol}//${location.host}/ws/stream/${id}`;

        ws = new WebSocket(url);
        ws.binaryType = 'arraybuffer';

        ws.onopen = () => {
            reconnectAttempts = 0;
            updateConnectionStatus('connected', 'Connected');
        };

        ws.onmessage = (event) => {
            if (!isPlaying) return;

            const data = new Uint8Array(event.data);
            if (data.length < 1) return;

            const frameType = data[0];
            const payload = data.slice(1);

            if (frameType === 0x01) {
                handleVideoFrame(payload);
            } else if (frameType === 0x02) {
                handleAudioChunk(payload);
            }
        };

        ws.onclose = () => {
            updateConnectionStatus('disconnected', 'Disconnected');
            scheduleReconnect(id);
        };

        ws.onerror = () => {
            updateConnectionStatus('disconnected', 'Error');
        };
    }

    function handleVideoFrame(jpegData) {
        const blob = new Blob([jpegData], { type: 'image/jpeg' });
        const url = URL.createObjectURL(blob);

        if (prevUrl) {
            URL.revokeObjectURL(prevUrl);
        }

        videoImg.onload = () => {
            const waitingOverlay = document.getElementById('waitingOverlay');
            if (waitingOverlay) {
                waitingOverlay.classList.add('hidden');
            }
            videoImg.classList.add('active');

            const resDisplay = document.getElementById('resolutionDisplay');
            if (resDisplay && videoImg.naturalWidth) {
                resDisplay.textContent = `${videoImg.naturalWidth}x${videoImg.naturalHeight}`;
            }
        };

        videoImg.src = url;
        prevUrl = url;

        frameCount++;
        const now = Date.now();
        if (now - lastFpsTime >= 1000) {
            currentFps = frameCount;
            frameCount = 0;
            lastFpsTime = now;
            const fpsDisplay = document.getElementById('fpsDisplay');
            if (fpsDisplay) {
                fpsDisplay.textContent = `${currentFps} FPS`;
            }
        }
    }

    function handleAudioChunk(pcmData) {
        if (isMuted || !pcmData || pcmData.byteLength < 2) return;

        try {
            if (!audioCtx) {
                audioCtx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: 16000 });
                audioGain = audioCtx.createGain();
                audioGain.gain.value = volume;
                audioGain.connect(audioCtx.destination);
            }

            if (audioCtx.state === 'suspended') {
                audioCtx.resume();
            }

            const int16 = new Int16Array(pcmData);
            const float32 = new Float32Array(int16.length);
            for (let i = 0; i < int16.length; i++) {
                float32[i] = int16[i] / 32768.0;
            }

            const buffer = audioCtx.createBuffer(1, float32.length, 16000);
            buffer.getChannelData(0).set(float32);

            const now = audioCtx.currentTime;
            if (nextPlayTime < now) {
                nextPlayTime = now + 0.02;
            }

            const source = audioCtx.createBufferSource();
            source.buffer = buffer;
            source.connect(audioGain);
            source.start(nextPlayTime);

            nextPlayTime += float32.length / 16000;
        } catch (e) {
        }
    }

    function updateConnectionStatus(status, text) {
        const dot = document.getElementById('connectionDot');
        const textEl = document.getElementById('connectionText');
        if (dot) {
            dot.className = 'connection-dot ' + status;
        }
        if (textEl) {
            textEl.textContent = text;
        }
    }

    function scheduleReconnect(id) {
        if (reconnectTimer) return;

        reconnectAttempts++;
        const delay = Math.min(1000 * Math.pow(2, reconnectAttempts), 30000);

        reconnectTimer = setTimeout(() => {
            reconnectTimer = null;
            connectWebSocket(id);
        }, delay);
    }

    function togglePlayPause() {
        isPlaying = !isPlaying;
        const btn = document.getElementById('playPauseBtn');
        if (btn) {
            if (isPlaying) {
                btn.innerHTML = '<svg width="24" height="24" viewBox="0 0 24 24" fill="white"><path d="M8 5v14l11-7z"/></svg>';
            } else {
                btn.innerHTML = '<svg width="24" height="24" viewBox="0 0 24 24" fill="white"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>';
            }
        }
    }

    function toggleMute() {
        isMuted = !isMuted;
        if (audioGain) {
            audioGain.gain.value = isMuted ? 0 : volume;
        }
        const btn = document.getElementById('muteBtn');
        if (btn) {
            if (isMuted) {
                btn.innerHTML = '<svg width="24" height="24" viewBox="0 0 24 24" fill="white"><path d="M16.5 12c0-1.77-1.02-3.29-2.5-4.03v2.21l2.45 2.45c.03-.2.05-.41.05-.63zm2.5 0c0 .94-.2 1.82-.54 2.64l1.51 1.51C20.63 14.91 21 13.5 21 12c0-4.28-2.99-7.86-7-8.77v2.06c2.89.86 5 3.54 5 6.71zM4.27 3L3 4.27 7.73 9H3v6h4l5 5v-6.73l4.25 4.25c-.67.52-1.42.93-2.25 1.18v2.06c1.38-.31 2.63-.95 3.69-1.81L19.73 21 21 19.73l-9-9L4.27 3zM12 4L9.91 6.09 12 8.18V4z"/></svg>';
            } else {
                btn.innerHTML = '<svg width="24" height="24" viewBox="0 0 24 24" fill="white"><path d="M3 9v6h4l5 5V4L7 9H3zm13.5 3c0-1.77-1.02-3.29-2.5-4.03v8.05c1.48-.73 2.5-2.25 2.5-4.02zM14 3.23v2.06c2.89.86 5 3.54 5 6.71s-2.11 5.85-5 6.71v2.06c4.01-.91 7-4.49 7-8.77s-2.99-7.86-7-8.77z"/></svg>';
            }
        }
    }

    function toggleFullscreen() {
        const container = document.querySelector('.stream-container');
        if (!document.fullscreenElement) {
            container.requestFullscreen().catch(() => {});
        } else {
            document.exitFullscreen();
        }
    }
})();
