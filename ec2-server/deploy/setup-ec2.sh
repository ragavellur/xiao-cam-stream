#!/bin/bash
set -e

echo "=== XIAO CAM Stream Server - EC2 Setup ==="

if [ "$EUID" -ne 0 ]; then
    echo "Please run as root"
    exit 1
fi

echo "Installing Go..."
if ! command -v go &> /dev/null; then
    cd /tmp
    wget -q https://go.dev/dl/go1.22.0.linux-amd64.tar.gz
    tar -C /usr/local -xzf go1.22.0.linux-amd64.tar.gz
    echo 'export PATH=$PATH:/usr/local/go/bin' >> /etc/profile.d/go.sh
    export PATH=$PATH:/usr/local/go/bin
fi

echo "Installing Caddy..."
apt-get update -qq
apt-get install -y -qq debian-keyring debian-archive-keyring apt-transport-https curl
curl -1sLf 'https://dl.cloudsmith.io/public/caddy/stable/gpg.key' | gpg --dearmor -o /usr/share/keyrings/caddy-stable-archive-keyring.gpg
curl -1sLf 'https://dl.cloudsmith.io/public/caddy/stable/debian.deb.txt' | tee /etc/apt/sources.list.d/caddy-stable.list
apt-get update -qq
apt-get install -y -qq caddy

echo "Creating application directory..."
mkdir -p /opt/xiao-cam
cp xiao-cam-stream /opt/xiao-cam/ 2>/dev/null || echo "Binary not found, build first with: go build -o xiao-cam-stream"
cp Caddyfile /etc/caddy/Caddyfile
cp deploy/xiao-cam.service /etc/systemd/system/

echo "Configuring firewall..."
ufw allow 80/tcp
ufw allow 443/tcp
ufw allow 9000/tcp
ufw allow 8080/tcp

echo "Starting services..."
systemctl daemon-reload
systemctl enable xiao-cam
systemctl start xiao-cam
systemctl restart caddy

echo "=== Setup complete ==="
echo "Server should be running at http://localhost:8080"
echo "Caddy reverse proxy should be at https://stream1.vellur.in"
