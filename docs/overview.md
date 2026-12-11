<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# OptiFi Core Engine — Architecture & System Overview

> Follows [DOC_PROTOCOL.md](DOC_PROTOCOL.md). For pending technical debt and deferred fixes, see [pending_improvements.md](pending_improvements.md).

---

## 1. Core Understanding

**OptiFi Core Engine** (`core/engine`, GitHub `optifi-org/core.engine`) is a privileged C++17 host daemon that bridges three layers:
1. **Host OS Network Stack**: Standard IPv4/IPv6 packets routed into a virtual network interface (`optifi0` on Linux, `OptiFi` on Windows).
2. **ESP32-S3 Hardware Node (`firmware/esp32-s3`)**: A microcontroller running TinyUSB Vendor bulk endpoints (`0x01` OUT / `0x81` IN), LwIP NAT/masquerading, and a Wi-Fi radio.
3. **Desktop Dashboards (`app/react-tauri` / `app/rust`)**: Unprivileged desktop applications communicating over local IPC (`/tmp/optifi.sock` on Linux, `\\.\pipe\OptiFiCommandPipe` on Windows).

### Why `core/engine` Exists as a Dedicated C++ Daemon
- **Privilege Boundary**: Provisioning kernel TUN/TAP interfaces and modifying default routing tables requires `root` (Linux) or `Administrator` (Windows). Keeping desktop GUIs unprivileged and isolating privileged network/USB operations inside `core/engine` prevents UI rendering code from running elevated.
- **Raw USB Bulk Throughput**: Standard USB CDC-ACM (virtual COM port) drivers introduce OS buffering delays and serial framing overhead. `core/engine` uses `libusb-1.0` bulk transfers directly against TinyUSB Vendor endpoints and drains up to 20 packets per poll cycle in each direction.
- **OS Stack Normalization**: Linux exposes a Layer-2 Ethernet TAP device (`IFF_TAP | IFF_NO_PI`), whereas Windows Wintun exposes a Layer-3 IP TUN device. `core/engine` presents a uniform Layer-2 Ethernet contract to `BRIDGE_ENGINE` by shimming Ethernet headers inside the Windows adapter.

```mermaid
flowchart LR
    OS["Host OS Network Stack"] <-->|"Linux: L2 TAP (optifi0) / Windows: L3 Wintun (OptiFi)"| ADP["I_ADAPTER"]
    ADP <-->|"Ethernet Frames (<= 2048 B)"| ENG["BRIDGE_ENGINE + OPTI_FRAME_CODEC"]
    ENG <-->|"7-Byte OPTI Frames (Bulk EP 0x01 / 0x81)"| HW["I_HARDWARE (USB_HARDWARE / MOCK_HARDWARE)"]
    HW <-->|"libusb-1.0 (VID 0x303A / PID 0x4001)"| FW["firmware/esp32-s3 (TinyUSB + LwIP NAT + Wi-Fi)"]
    UI["app/react-tauri or app/rust"] <-->|"Unix Socket / Named Pipe"| IPC["I_IPC_SERVER + IPC_CODEC"]
    IPC <-->|"Presets & Telemetry"| ENG
```

---

## 2. Design Rationale & Codebase Conventions

| Convention | Rule | Rationale |
| :--- | :--- | :--- |
| **Zero Namespaces** | No `namespace optifi` or anonymous `namespace {}`; file-private symbols use `static`. | Eliminates nested namespace qualification while keeping symbols concise and explicit. |
| **Types & Globals** | `ALL_CAPS_WITH_UNDERSCORE` (`BRIDGE_ENGINE`, `I_ADAPTER`, `G_ENGINE_INSTANCE`). | Distinguishes types, enums, macros, and globals from local variables and methods on sight. |
| **Methods vs. Free Functions** | Class methods use `camelCase` (`readPacket`); independent functions use `snake_case` (`create_adapter`, `main`). | Separates object-bound behavior from factory, OS-callback, and entrypoint functions. |
| **Variables & Files** | Variables use `camelCase` (`m_rxState`, `packetSize`); filenames use `snake_case`. | Keeps naming consistent across case-sensitive Linux and case-insensitive Windows filesystems. |
| **Minimal STL on Hot Paths** | Avoids `std::function`, `std::vector`, `std::string`, `std::optional`, and `<iostream>` on packet paths. | Eliminates per-packet heap allocations, type-erasure indirection, and `std::endl` flushes; uses fixed buffers, `std::snprintf`, and raw function pointers. |
| **Centralized Constants & Macros** | All constants and utility macros reside in `common/include/config/`. | Prevents literal drift across Linux, Windows, and protocol codecs. |
| **Library + Test Target Split** | `CMakeLists.txt` compiles `optifi_core_lib` without `main.cpp`. | Allows `tests/test_core_engine.cpp` to test `BRIDGE_ENGINE::stepOnce()` and codecs deterministically without root or hardware. |

---

## 3. Documentation Map

- **Protocols**: [protocols/wire_and_ipc.md](protocols/wire_and_ipc.md)
- **Common Modules**:
  - [modules/config_and_macros.md](modules/config_and_macros.md)
  - [modules/protocol_and_ipc.md](modules/protocol_and_ipc.md)
  - [modules/adapter_and_hardware.md](modules/adapter_and_hardware.md)
  - [modules/engine_and_entry.md](modules/engine_and_entry.md)
- **Platform Drivers**:
  - [platforms/linux.md](platforms/linux.md)
  - [platforms/windows.md](platforms/windows.md)
- **Planning & History**:
  - [pending_improvements.md](pending_improvements.md) — Deferred fixes, stubbed flows, and optimization backlog
  - [changelog.md](changelog.md) — Refactoring record and verification matrix
  - [ARCH.md](ARCH.md), [UBUNTU.md](UBUNTU.md), [WINDOWS.md](WINDOWS.md) — OS build and execution guides
