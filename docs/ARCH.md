<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Arch Linux Build Guide (Core Engine)

## 1. Prerequisites
You need a C++17 compiler, CMake, and the `libusb` development package.

```bash
sudo pacman -Syu
sudo pacman -S base-devel cmake pkg-config libusb iproute2 ethtool
```

## 2. Compilation
Compile the daemon using the provided build script.
```bash
./scripts/build.sh
```

## 3. Running
The Core Engine modifies kernel routing tables and provisions virtual TAP devices. **It must be run as root.**
```bash
sudo ./scripts/run.sh
```
