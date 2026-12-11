<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Core Engine Refactoring & Verification Log

> Follows [DOC_PROTOCOL.md](DOC_PROTOCOL.md).

---

## Refactoring History

| Area | Legacy Source | Refactored Target | Key Architectural Improvements & Fixes |
| :--- | :--- | :--- | :--- |
| **Config & Macros** | Inline literals across `main.cpp`, `PlatformLinux.cpp`, `PlatformWindows.cpp`, `UsbHardware.cpp` | [optifi_macros.h](../common/include/config/optifi_macros.h), [engine_constants.h](../common/include/config/engine_constants.h) | Centralized protocol, USB, timing, network, IPC, and log-tag constants; replaced `<iostream>` flushes with `OPTIFI_LOG_*` macros. |
| **OPTI Framing** | Inline header assembly and `static RxState` locals inside `main()` | [opti_protocol.h](../common/include/protocol/opti_protocol.h), [opti_protocol.cpp](../common/src/protocol/opti_protocol.cpp) | Created re-entrant `OPTI_FRAME_CODEC` with raw `FRAME_CALLBACK_FN`; fixed `'O'`-before-`'OPTI'` magic resynchronization defect. |
| **IPC Codec** | Duplicated string parsing/formatting in `LinuxIpcServer` and `WindowsIpcServer` | [i_ipc_server.h](../common/include/ipc/i_ipc_server.h), [ipc_protocol.h](../common/include/ipc/ipc_protocol.h), [ipc_protocol.cpp](../common/src/ipc/ipc_protocol.cpp) | Unified `IPC_CODEC` (`parseCommand`, `formatTelemetry`, `formatMessage`, `formatBridgeStats`) using zero-allocation `std::snprintf`. |
| **Hardware Layer** | Broken Linux `MockHardware` (missing `isConnected`) and inline Windows `MockHardware` | [mock_hardware.h](../common/include/hardware/mock_hardware.h), [mock_hardware.cpp](../common/src/hardware/mock_hardware.cpp), [usb_hardware.h](../common/include/hardware/usb_hardware.h) | Unified `MOCK_HARDWARE` and isolated `USB_HARDWARE` under `hardware/`. |
| **Network & Telemetry** | Flat headers using `std::vector` | [packet_processor.h](../common/include/network/packet_processor.h), [profiler.h](../common/include/telemetry/profiler.h) | Moved to `network/` and `telemetry/`; `PACKET_PROCESSOR::createIcmpReply` writes into caller buffers without heap allocation. |
| **Engine & Main** | 264-line `main.cpp` with `g_Running`, `g_DebugStage`, and forward declarations | [bridge_engine.h](../common/include/engine/bridge_engine.h), [bridge_engine.cpp](../common/src/engine/bridge_engine.cpp), [platform_factory.h](../common/include/platform/platform_factory.h), [main.cpp](../common/src/main.cpp) | Extracted `BRIDGE_ENGINE` with `stepOnce()` for deterministic testing; reduced `main.cpp` to composition root. |
| **Linux Platform** | Single 246-line `PlatformLinux.cpp` | `platform/linux/include/{linux_adapter.h,linux_ipc_server.h}`, `platform/linux/src/{linux_adapter.cpp,linux_ipc_server.cpp,linux_platform_utils.cpp,linux_factory.cpp}` | Segregated concerns; fixed `m_fd = -1` reset in `LINUX_ADAPTER::shutdown()`. |
| **Windows Platform** | Single 324-line `PlatformWindows.cpp` with per-packet `GetProcAddress` | `platform/windows/include/{wintun_api.h,ethernet_frame_shim.h,windows_adapter.h,windows_ipc_server.h}`, `platform/windows/src/*` | Cached `wintun.dll` exports once in `WINTUN_API` using `third-party/wintun/wintun.h`; extracted `ETHERNET_FRAME_SHIM`. |
| **Naming & Style** | Nested `optifi::core::...`, `std::function<void()>`, mixed PascalCase | Zero namespaces, `ALL_CAPS_WITH_UNDERSCORE` types/globals, `camelCase` methods/vars, `snake_case` free functions/files | Verified 0 namespaces via `grep -rn "namespace " common platform tests`. |

---

## Verification Matrix

| Check | Command | Scope & Outcome |
| :--- | :--- | :--- |
| **Linux CMake Build** | `./scripts/build.sh` | Passed across all 16 targets (`optifi_core_lib`, `optifi-core-engine`, `optifi_tests`) with `-Wall -Wextra` and zero warnings. |
| **C++ Unit Tests** | `ctest --test-dir build --output-on-failure` | Passed (`1/1`: `OPTI_FRAME_CODEC`, `IPC_CODEC`, `PACKET_PROCESSOR`, and `BRIDGE_ENGINE::stepOnce()` with fake adapter/hardware/IPC). |
| **Windows Build** | `.\scripts\build.ps1` | Not run on this Linux host (no MinGW cross-compiler installed). |
| **Live Root Bridge** | `sudo ./scripts/run.sh` / `./scripts/test_linux.sh` | Not run (requires root privileges and ESP32 USB hardware). |
