<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Core Engine — Pending Improvements & Deferred Fixes

> Centralizes all known technical debt, unimplemented stubs, cross-repo protocol mismatches, and optimization candidates for `core/engine`. Implementation references remain strictly scoped to current behavior.

---

## 1. Cross-Repo Protocol & Feature Gaps

| Item | Status | Location | Action Needed |
| :--- | :--- | :--- | :--- |
| **Power Preset Enum Value Mismatch** | `[MISMATCH]` | `common/include/ipc/i_ipc_server.h` vs. `firmware/esp32-s3` (`optifi_config.h`) | `core/engine` defines `PERFORMANCE=0, BATTERY=1, BALANCED=2`, whereas `firmware/esp32-s3` defines `OPTIFI_MODE_PERFORMANCE=0, OPTIFI_MODE_BALANCED=1, OPTIFI_MODE_SAVER=2`. Map `BATTERY -> 2` and `BALANCED -> 1` in `BRIDGE_ENGINE::syncPowerPreset()` or align the enum values. |
| **Control Frame RX Parsing** | `[MISMATCH]` | `common/src/protocol/opti_protocol.cpp` | `OPTI_FRAME_CODEC::feedBytes` assumes `LEN_LO`/`LEN_HI` for all packet types, while `firmware/esp32-s3` (`optifi_usb.c`) branches on `OPTIFI_PKT_CONTROL` into 2-byte `CTRL_SUB` + `CTRL_VAL`. Handle `CONTROL`, `STATUS (0x02)`, and `CREDIT (0x03)` types explicitly if firmware transmits them to host. |
| **Wi-Fi Scanning (`SCAN_WIFI` / `OPTIFI_CTRL_SCAN`)** | `[PARTIAL]` | `BRIDGE_ENGINE`, `I_IPC_SERVER`, `firmware/esp32-s3` | Poll `m_ipcServer->hasPendingScan()` in `BRIDGE_ENGINE`, send `OPTIFI_CTRL_SCAN (0x10)` over USB, implement scan execution in `firmware/esp32-s3`, and forward `MSG\|WIFI_LIST\|...` back over IPC. |
| **USB Flow-Control Credits** | `[STUBBED]` | `BRIDGE_ENGINE::publishPeriodicStats` | Currently broadcasts hardcoded `OPTIFI_DEFAULT_CREDITS` (`32`). Wire `OPTIFI_PKT_CREDIT (0x03)` accounting between `firmware/esp32-s3` and `BRIDGE_ENGINE`. |

---

## 2. Core Engine Module Improvements

| Module | Improvement Needed |
| :--- | :--- |
| **Config & Macros** (`engine_constants.h`, `optifi_macros.h`) | Load runtime overrides from `config/` instead of compile-time constants only; add `#ifdef OPTIFI_ENABLE_DEBUG_LOGS` compile-time log filtering; ensure macro arguments (`OPTIFI_PACK_U16_LE`, `OPTIFI_WRITE_U16_BE`) remain side-effect free. |
| **OPTI Frame Codec** (`opti_protocol.cpp`) | Add unit test covering single-byte chunking across a full 2048-byte payload; add optional header CRC/sequence byte for drop detection. |
| **IPC Codec** (`ipc_protocol.cpp`) | Replace `std::strstr` substring command matching with line-delimited tokenization / exact match to handle coalesced IPC reads safely. |
| **USB Hardware** (`usb_hardware.cpp`) | Protect `sendPacket`/`readPacket` `m_handle` access if multi-threaded USB access is introduced, or transition from synchronous `libusb_bulk_transfer` (`5ms` timeout) to async `libusb_submit_transfer` queues. |
| **Packet Processor** (`packet_processor.cpp`) | Currently `[RESERVED]` (instantiated in `BRIDGE_ENGINE`, unused). Wire local ICMP diagnostics or remove; note `isIpv4`/`isIcmpEchoRequest` expect L3 IP headers at offset `0`, not L2 Ethernet frames. |
| **Profiler** (`profiler.cpp`) | Currently `[RESERVED]` (`BRIDGE_ENGINE` sends hardcoded `OPTIFI_DUMMY_CPU_COST_US = 50`). Wrap packet loops with `startPacketTrace()` / `endPacketTrace()` and prefer `std::chrono::steady_clock`. |
| **Bridge Engine** (`bridge_engine.cpp`) | Replace `std::time(nullptr)` with `std::chrono::steady_clock` for monotonic reconnect/stats intervals; replace `1s` watchdog sleep with condition variable wakeup to eliminate shutdown delay. |
| **Adapter Interface** (`i_adapter.h`, `platform_factory.h`) | Pass `const PLATFORM_CONFIG&` into `create_adapter()` instead of reading compile-time `OPTIFI_*` defaults inside adapters. |
| **Hardware Fallback Policy** (`linux_factory.cpp` vs `windows_factory.cpp`) | Unify `MOCK_HARDWARE` fallback behavior behind a CLI flag (e.g., `--mock-hw`) rather than diverging between Linux and Windows. |

---

## 3. Platform-Specific Improvements

### Linux (`platform/linux/`)
- Replace `std::system("sudo ip ...")` calls in `LINUX_ADAPTER::configureInterface()` with Netlink (`RTM_NEWADDR`, `RTM_NEWROUTE`) or `fork`/`execvp` (daemon already runs as root).
- Add route/interface teardown in `LINUX_ADAPTER::shutdown()`.
- Unify `LINUX_IPC_SERVER::broadcastMessage()` on `send(..., MSG_NOSIGNAL)` and synchronize `m_clientFd` access between `handleClient` close and engine broadcasts.
- Buffer partial socket reads until `\n` in `LINUX_IPC_SERVER::handleClient()`.

### Windows (`platform/windows/`)
- Replace PowerShell subprocess spawning in `WINDOWS_ADAPTER::configureNetwork()` with IP Helper Win32 APIs (`CreateIpForwardEntry2`, `CreateUnicastIpAddressEntry`, `SetIpInterfaceEntry`).
- Wait on Wintun's `m_waitEvent` (`WaitForSingleObject`) when idle instead of fixed microsecond polling.
- Convert `WINDOWS_IPC_SERVER` to overlapped Named Pipe I/O (`FILE_FLAG_OVERLAPPED`) so `stopListening()` cancels `ConnectNamedPipe` immediately.
- Run `ETHERNET_FRAME_SHIM` unit tests on Linux as well (the implementation has zero Win32 dependencies).
