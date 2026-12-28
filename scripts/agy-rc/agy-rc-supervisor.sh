#!/bin/sh
set -u
NAME="begonia-pmos"
export HOME=/home/user
podman start agy-box >/dev/null 2>&1 || true
while true; do
    if ! podman ps --format '{{.Names}}' | grep -qx agy-box; then
        podman start agy-box >/dev/null 2>&1 || true
        sleep 2
    fi
    if ! podman exec -e HOME=/home/user -e GODEBUG=netdns=cgo agy-box /home/user/.local/bin/agy remote-control status 2>/dev/null | grep -q 'active'; then
        if podman exec agy-box getent hosts daily-cloudcode-pa.googleapis.com >/dev/null 2>&1; then
            podman exec -e HOME=/home/user -e GODEBUG=netdns=cgo agy-box /home/user/.local/bin/agy remote-control start --name "$NAME" >/dev/null 2>&1 || true
        fi
    fi
    sleep 30
done
