<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Adapter, Hardware, Network & Telemetry Modules

> Covers [i_adapter.h](../../common/include/adapter/i_adapter.h), [i_hardware.h](../../common/include/hardware/i_hardware.h), [usb_hardware.h](../../common/include/hardware/usb_hardware.h), [mock_hardware.h](../../common/include/hardware/mock_hardware.h), [packet_processor.h](../../common/include/network/packet_processor.h), and [profiler.h](../../common/include/telemetry/profiler.h).

---

## 1. `I_ADAPTER` (`i_adapter.h`)

### Core Understanding
Represents the OS virtual network interface (`optifi0` TAP on Linux, `OptiFi` Wintun on Windows) as a uniform Layer-2 Ethernet packet source and sink.

### Methods
- `initialize()`: Creates/opens the OS virtual NIC and applies IP, MTU, and routing configuration.
- `startSession(uint32_t bufferSize)`: Allocates/starts the receive ring or read buffer (`0x100000` bytes).
- `shutdown()`: Tears down the session and closes OS handles.
- `readPacket(uint32_t* outPacketSize)`: Non-blocking/short-poll read returning pointer to a Layer-2 Ethernet frame or `nullptr`.
- `releasePacket(const uint8_t* packet)`: Releases buffer ownership back to the adapter after copying/sending.
- `sendPacket(const uint8_t* packet, uint32_t packetSize)`: Injects a Layer-2 Ethernet frame received from USB back into the OS network stack.

---

## 2. `I_HARDWARE`, `USB_HARDWARE` & `MOCK_HARDWARE`

### Core Understanding
Abstracts the physical transport to the ESP32 bridge (`USB_HARDWARE` via `libusb-1.0` bulk transfers, or `MOCK_HARDWARE` when running without hardware).

### Why It Was Implemented
Decouples `BRIDGE_ENGINE` from `libusb` APIs so unit tests can inject fake hardware and Windows can fall back to `MOCK_HARDWARE` if no ESP32 is connected. Previously `PlatformLinux.cpp` contained a broken `MockHardware` missing `isConnected()` and `PlatformWindows.cpp` defined an inline duplicate inside `create_hardware()`.

### `USB_HARDWARE` Methods & Implementation (`usb_hardware.h` / `usb_hardware.cpp`)
- `USB_HARDWARE(vid, pid, outEndpoint, inEndpoint)`: Stores `0x303A`, `0x4001`, `0x01`, `0x81`; initializes `m_ctx = nullptr`, `m_handle = nullptr`.
- `initialize()`: Acquires `m_mutex`, initializes `libusb_init(&m_ctx)`, opens device via `libusb_open_device_with_vid_pid`, calls `PLATFORM_UTILS::configureUsbDevice(m_handle)`, and claims interface `0` (`OPTIFI_USB_INTERFACE_IDX`).
- `sendPacket(data, size)`: Calls `libusb_bulk_transfer` on `m_outEndpoint` with `OPTIFI_USB_SEND_TIMEOUT_MS` (`10ms`). Ignores `LIBUSB_ERROR_TIMEOUT`; calls `disconnect()` on `LIBUSB_ERROR_NO_DEVICE` or `LIBUSB_ERROR_IO`.
- `readPacket(buffer, maxSize)`: Calls `libusb_bulk_transfer` on `m_inEndpoint` with `OPTIFI_USB_READ_TIMEOUT_MS` (`5ms`). Returns bytes read (`>= 0`) on success/timeout, or `-1` on fatal error after `disconnect()`.
- `isConnected()`: Returns `m_handle != nullptr`.
- `disconnect()`: Acquires `m_mutex`, releases interface `0`, closes `m_handle`, and calls `libusb_exit(m_ctx)`.

### `MOCK_HARDWARE` Methods (`mock_hardware.h` / `mock_hardware.cpp`)
- `initialize()`: Sets `m_connected = true` and logs `[HW] MOCK: Initialized`.
- `sendPacket` / `readPacket`: No-op (`readPacket` always returns `0`).
- `isConnected()` / `disconnect()`: Tracks `m_connected`.

---

## 3. `PACKET_PROCESSOR` (`packet_processor.h` / `packet_processor.cpp`)

### Core Understanding
Inspects raw IPv4 packets and builds ICMP Echo Reply packets with recalculated RFC 1071 16-bit one's complement checksums.

### Methods
- `isIpv4(packet, size)`: Checks `size >= 20` and `(packet[0] >> 4) == 4`.
- `isIcmpEchoRequest(packet, size)`: Checks `size >= 34`, IPv4, protocol `0x01` (ICMP), `ipHeaderLen >= 20`, and ICMP type `0x08`.
- `createIcmpReply(requestPacket, size, outReplyBuf, outCap, outSize)`: Copies `requestPacket` into caller buffer `outReplyBuf` (zero `std::vector` allocation), swaps source/destination IPv4 addresses (`bytes 12..15` and `16..19`), sets ICMP type `0x00`, and computes checksum via `calculateChecksum`.
- `calculateChecksum(data, length)`: Sums big-endian 16-bit words with carry folding and returns `~sum`.

---

## 4. `PROFILER` (`profiler.h` / `profiler.cpp`)

### Core Understanding
Measures per-packet processing latency in microseconds using `std::chrono::high_resolution_clock`.

### Symbols & Methods
- `PACKET_METRICS`: `{ uint64_t processingTimeMicroseconds; size_t bytesTransferred; }`.
- `startPacketTrace()`: Captures `m_startTime`.
- `endPacketTrace(packetSizeBytes)`: Computes elapsed microseconds and stores `m_lastMetrics`.
- `getLastPacketMetrics()`: Returns `m_lastMetrics`.

> For deferred hardware, packet-processor, and profiler work, see [pending_improvements.md](../pending_improvements.md).
