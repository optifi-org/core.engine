#!/bin/bash

# Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
# Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
# External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.

# OptiFi Chrome Testing Script (supports preset selection without breaking daily-driver routes/DNS)

set -euo pipefail

if [ "${EUID:-$(id -u)}" -eq 0 ]; then
  echo "ERROR: Do NOT run this script with sudo!"
  exit 1
fi

PRESET=""
TARGET_URL="https://fast.com"
DISABLE_IPV6_TMP=1
IFACE="${OPTIFI_ADAPTER:-optifi0}"
GATEWAY="${OPTIFI_GATEWAY:-10.137.137.2}"
IPC_SOCK="${OPTIFI_IPC_SOCK:-/tmp/optifi.sock}"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --preset)
            PRESET="${2:-}"
            shift 2
            ;;
        --url)
            TARGET_URL="${2:-https://fast.com}"
            shift 2
            ;;
        --no-ipv6-override)
            DISABLE_IPV6_TMP=0
            shift
            ;;
        -h|--help)
            echo "Usage: $0 [--preset performance|balanced|battery] [--url https://fast.com] [--no-ipv6-override]"
            exit 0
            ;;
        *)
            echo "Unknown option: $1"
            exit 1
            ;;
    esac
done

ADDED_METRIC0=0
ADDED_V6_BLACKHOLE=0

cleanup() {
    echo ">>> Chrome closed or script aborted. Cleaning up temporary test overrides..."
    if [ "$ADDED_METRIC0" -eq 1 ]; then
        sudo ip route del default via "$GATEWAY" dev "$IFACE" metric 0 2>/dev/null || true
    fi
    if [ "$ADDED_V6_BLACKHOLE" -eq 1 ]; then
        sudo ip -6 route del ::/0 dev lo metric 1 2>/dev/null || true
    fi
    rm -rf /tmp/optifi-chrome-test
    echo ">>> Cleanup complete."
}
trap cleanup EXIT INT TERM

if ! ip link show dev "$IFACE" >/dev/null 2>&1; then
    echo "ERROR: $IFACE interface is not active. Start OptiFi Core Engine / forge deploy first."
    exit 1
fi

if [ -n "$PRESET" ]; then
    case "$(echo "$PRESET" | tr '[:upper:]' '[:lower:]')" in
        performance|perf|1) IPC_CMD="SET_PERFORMANCE" ;;
        balanced|bal|2)     IPC_CMD="SET_BALANCED" ;;
        battery|bat|3)      IPC_CMD="SET_BATTERY" ;;
        *)
            echo "ERROR: Invalid --preset '$PRESET'. Use performance, balanced, or battery."
            exit 1
            ;;
    esac
    if [ -S "$IPC_SOCK" ] && command -v python3 >/dev/null 2>&1; then
        python3 - "$IPC_SOCK" "$IPC_CMD" <<'PY'
import socket, sys
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.sendall((sys.argv[2] + "\n").encode())
s.close()
PY
        echo ">>> Switched engine preset -> $IPC_CMD"
    else
        echo "WARNING: $IPC_SOCK not found; skipping preset command."
    fi
fi

# Ensure static neighbor exists if launched standalone without daily-driver linux_adapter init
if ! ip neigh show dev "$IFACE" | grep -q "$GATEWAY"; then
    sudo ip neigh replace "$GATEWAY" lladdr 02:00:00:13:37:01 dev "$IFACE" nud permanent
fi

echo ">>> Checking if $IFACE is routing to the internet..."
DNS_OK=1
if ! getent ahostsv4 api.ipify.org >/dev/null 2>&1; then
    DNS_OK=0
fi

REGULAR_IP=$(curl -4 -s --max-time 3 https://api.ipify.org || echo "FAILED")
OPTIFI_IP=$(curl -4 -s --max-time 3 --interface "$IFACE" https://api.ipify.org || echo "FAILED")

echo "Default IPv4 IP: $REGULAR_IP"
echo "OptiFi ($IFACE) IP: $OPTIFI_IP"

if [ -z "$OPTIFI_IP" ] || [ "$OPTIFI_IP" = "FAILED" ]; then
    RAW_IP=$(curl -4 -s --max-time 3 --interface "$IFACE" https://1.1.1.1/cdn-cgi/trace | sed -n 's/^ip=//p' || true)
    if [ "$DNS_OK" -eq 0 ] && [ -n "$RAW_IP" ]; then
        echo "ERROR: $IFACE raw IPv4 routing WORKS (public IP $RAW_IP), but host DNS lookup failed."
        echo "Check /etc/resolv.conf (NetworkManager may have cleared it on interface change; OptiFi restores 1.1.1.1 within ~1s)."
    else
        echo "ERROR: $IFACE is not reaching the internet (dns_ok=$DNS_OK raw_ip=${RAW_IP:-none}). Ensure ESP32 Wi-Fi is ONLINE first."
    fi
    exit 1
fi

# Only add metric 0 route if another interface currently holds a lower/equal metric IPv4 default
if ip -4 route show default | grep -qv "dev $IFACE"; then
    sudo ip route replace default via "$GATEWAY" dev "$IFACE" metric 0 onlink
    ADDED_METRIC0=1
fi

# Prevent Chrome Happy-Eyeballs IPv6 bypass when another interface (e.g., wlan0) has global IPv6
if [ "$DISABLE_IPV6_TMP" -eq 1 ] && ip -6 route show | grep -q "dev "; then
    if sudo ip -6 route replace ::/0 dev lo metric 1 2>/dev/null; then
        ADDED_V6_BLACKHOLE=1
    fi
fi

echo ">>> Launching isolated Google Chrome ($TARGET_URL)..."
google-chrome-stable --user-data-dir=/tmp/optifi-chrome-test --no-first-run --new-window "$TARGET_URL"
