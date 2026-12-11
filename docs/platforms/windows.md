<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Windows Platform Implementation

> Covers [wintun_api.h](../../platform/windows/include/wintun_api.h), [wintun_api.cpp](../../platform/windows/src/wintun_api.cpp), [ethernet_frame_shim.h](../../platform/windows/include/ethernet_frame_shim.h), [ethernet_frame_shim.cpp](../../platform/windows/src/ethernet_frame_shim.cpp), [windows_adapter.h](../../platform/windows/include/windows_adapter.h), [windows_adapter.cpp](../../platform/windows/src/windows_adapter.cpp), [windows_ipc_server.h](../../platform/windows/include/windows_ipc_server.h), [windows_ipc_server.cpp](../../platform/windows/src/windows_ipc_server.cpp), [windows_platform_utils.cpp](../../platform/windows/src/windows_platform_utils.cpp), and [windows_factory.cpp](../../platform/windows/src/windows_factory.cpp).

---

## 1. `WINTUN_API` (`wintun_api.h` / `wintun_api.cpp`)

### Core Understanding
Wintun (`wintun.dll`) is WireGuard's high-performance Layer-3 ring-buffer TUN driver for Windows. It is loaded dynamically at runtime via `LoadLibraryA` and `GetProcAddress`.

### Why It Was Implemented
The original `PlatformWindows.cpp` re-declared custom `void*` typedefs and called `GetProcAddress` inside `readPacket()` and `sendPacket()` on every single packet. `WINTUN_API` uses the official [wintun.h](../../third-party/wintun/wintun.h) types, resolves all 9 DLL exports once in `load()`, and unloads `m_lib` cleanly via RAII in `~WINTUN_API()`.

### Members & Methods
- Macro `OPTIFI_LOAD_WINTUN_PROC(lib, member, type, symbolName)`: Resolves and validates each export; aborts and unloads on missing symbols.
- Cached function pointers: `createAdapter`, `closeAdapter`, `startSession`, `endSession`, `getReadWaitEvent`, `receivePacket`, `releaseReceivePacket`, `allocateSendPacket`, `sendPacket`.
- `load()`, `unload()`, `isLoaded()`.

---

## 2. `ETHERNET_FRAME_SHIM` (`ethernet_frame_shim.h` / `ethernet_frame_shim.cpp`)

### Core Understanding
Wintun delivers/accepts **Layer-3** IP packets (starting with IP version nibble `4` or `6`), whereas the ESP32 bridge expects **Layer-2** Ethernet frames (`dst MAC[6] + src MAC[6] + EtherType[2] + IP`).

### Methods
- `wrapIpPacket(ipPacket, ipSize, outEthFrame, outCap, outEthSize)`: Inspects `ipPacket[0] >> 4` (`4` -> `0x0800`, `6` -> `0x86DD`), prepends `OPTIFI_USB_MAC` + `OPTIFI_HOST_MAC` + big-endian EtherType, and copies the IP payload.
- `unwrapEthernetFrame(frameData, frameSize, outPayload, outPayloadSize)`: Checks `frameSize >= 14` and EtherType (`0x0800` or `0x86DD`), stripping the 14-byte Ethernet header before passing L3 IP bytes to Wintun.

---

## 3. `WINDOWS_ADAPTER` (`windows_adapter.h` / `windows_adapter.cpp`)

### Methods & Implementation
- `WINDOWS_ADAPTER(name)`: Converts ASCII `name` into `wchar_t m_name[128]`.
- `initialize()`: Calls `m_wintun.load()`, creates Wintun adapter (`OPTIFI_WIN_TUNNEL_TYPE = L"OptiFi"`), and calls `configureNetwork()`.
- `startSession(bufferSize)`: Starts Wintun ring session and retrieves `m_waitEvent`.
- `shutdown()`: Calls `endSession`, `closeAdapter`, and `m_wintun.unload()`.
- `readPacket(outPacketSize)`: Calls `m_wintun.receivePacket`, wraps IP packet via `ETHERNET_FRAME_SHIM::wrapIpPacket` into `m_rxFrame[4096]`, and releases Wintun ring packet immediately.
- `sendPacket(packet, packetSize)`: Unwraps L2 header via `ETHERNET_FRAME_SHIM::unwrapEthernetFrame`, allocates Wintun send buffer, copies payload, and calls `m_wintun.sendPacket`.
- `configureNetwork()` / `runPowershellCommand()` / `runSystemCommand()`: Runs PowerShell `NetAdapter` / `NetIPAddress` / `NetRoute` cmdlets to set `10.137.137.1/24`, gateway `10.137.137.2`, DNS `1.1.1.1,8.8.8.8`, metric `1`, default route, and `8.8.8.8/32`.

---

## 4. `WINDOWS_IPC_SERVER` (`windows_ipc_server.h` / `windows_ipc_server.cpp`)

- Hosts duplex message-mode Named Pipe `\\.\pipe\OptiFiCommandPipe` (`OPTIFI_WIN_PIPE_BUF_SIZE = 1024`).
- `handleClient()` polls `PeekNamedPipe` (`10ms` idle sleep), reads commands, and parses via `IPC_CODEC::parseCommand()`.
- `broadcastTelemetry()` and `broadcastMessage()` protect `WriteFile` with `std::mutex m_writeMutex`.

---

## 5. `windows_platform_utils.cpp` & `windows_factory.cpp`

- `G_WIN_SHUTDOWN_CALLBACK` & `windows_console_handler`: Handles `CTRL_C_EVENT`, `CTRL_BREAK_EVENT`, `CTRL_CLOSE_EVENT`.
- `PLATFORM_UTILS::configureUsbDevice`: Intentionally skips `libusb_reset_device` and `libusb_set_auto_detach_kernel_driver` on WinUSB.
- `create_hardware()`: Attempts `USB_HARDWARE::initialize()` and falls back to `MOCK_HARDWARE` if no hardware is attached.

> For Windows-specific pending improvements, see [pending_improvements.md](../pending_improvements.md).
