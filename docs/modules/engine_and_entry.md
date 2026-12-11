<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Engine Orchestration, Platform Utilities & Entrypoint

> Covers [bridge_engine.h](../../common/include/engine/bridge_engine.h), [bridge_engine.cpp](../../common/src/engine/bridge_engine.cpp), [platform_utils.h](../../common/include/platform/platform_utils.h), [platform_factory.h](../../common/include/platform/platform_factory.h), and [main.cpp](../../common/src/main.cpp).

---

## 1. `PLATFORM_UTILS` & `platform_factory.h`

### Core Understanding
Isolates OS-specific setup (`SIGINT`/`SetConsoleCtrlHandler`, default IPC/adapter strings, USB reset/detach quirks) and factory creation from `BRIDGE_ENGINE` and `main.cpp`.

### Types & Functions

| Symbol | File | Purpose |
| :--- | :--- | :--- |
| `SHUTDOWN_CALLBACK_FN` | `platform_utils.h` | `void (*)(void)` raw callback pointer replacing `std::function<void()>`. |
| `PLATFORM_CONFIG` | `platform_utils.h` | `{ ipcPath, adapterName, staticIp, gatewayIp, subnetMask }`. |
| `PLATFORM_UTILS::setupSignalHandler` | `platform_utils.h` | Installs OS signal/console interrupt handler invoking `onShutdown`. |
| `PLATFORM_UTILS::getDefaultConfig` | `platform_utils.h` | Returns OS-specific `PLATFORM_CONFIG` populated from `engine_constants.h`. |
| `PLATFORM_UTILS::configureUsbDevice` | `platform_utils.h` | Runs OS-specific `libusb` setup before claiming interface `0`. |
| `create_adapter(name)` | `platform_factory.h` | Free factory function implemented in `linux_factory.cpp` or `windows_factory.cpp`. |
| `create_ipc_server(path)` | `platform_factory.h` | Free factory function returning `LINUX_IPC_SERVER` or `WINDOWS_IPC_SERVER`. |
| `create_hardware()` | `platform_factory.h` | Free factory function returning `USB_HARDWARE` (or `MOCK_HARDWARE` fallback on Windows). |

---

## 2. `BRIDGE_ENGINE` (`bridge_engine.h` / `bridge_engine.cpp`)

### Core Understanding
Owns the runtime lifecycle of the core engine: initializing subsystems, running the poll loop, monitoring hang stages via a watchdog thread, syncing power presets, reconnecting USB hardware, and shuttling packets bidirectionally.

### Why It Was Implemented
Previously all orchestration lived directly in `main()`, tightly coupled to global variables (`g_Running`, `g_DebugStage`) and un-testable without running an infinite loop. Encapsulating the loop in `BRIDGE_ENGINE` with dependency injection (`I_ADAPTER`, `I_HARDWARE`, `I_IPC_SERVER`) enables deterministic single-tick unit testing via `stepOnce()`.

### Types & Public Methods

| Symbol | Purpose |
| :--- | :--- |
| `ENGINE_STAGE` | `enum class` (`STARTUP`, `LOOP_TOP`, `ADAPTER_READ`, `USB_SEND`, `USB_READ`, `IPC_WRITE`, `SLEEP`) tracked atomically for watchdog diagnostics. |
| `BRIDGE_STATS` | `struct { uint64_t txPackets; uint64_t rxPackets; }`. |
| `BRIDGE_ENGINE(...)` | Takes ownership of `I_ADAPTER`, `I_HARDWARE`, `I_IPC_SERVER`, and `ipcPath`. |
| `~BRIDGE_ENGINE()` | Calls `stop()`, joins watchdog thread, calls `m_adapter->shutdown()`, `m_hardware->disconnect()`, and `m_ipcServer->stopListening()`. |
| `initialize()` | Starts IPC listener, attempts hardware init (continues if unplugged), initializes adapter and `startSession(0x100000)` (returns `false` on failure). |
| `run()` | Sets `m_running = true`, starts watchdog thread, loops `stepOnce()` until `stop()`, then joins watchdog thread. |
| `stop()` | Thread-safe (`m_running.store(false)`) shutdown trigger called from signal handler. |
| `stepOnce()` | Executes one poll iteration (stats -> reconnect -> preset sync -> OS->USB -> USB->OS -> idle sleep). |
| `getStats()` | Returns `const BRIDGE_STATS&` (`txPackets`, `rxPackets`). |

### Private Helpers & Loop Flow
- `publishPeriodicStats(now)`: Every `1s` (`OPTIFI_STATS_INTERVAL_SEC`), logs TX/RX counts and broadcasts `BRIDGE_STATS|<tx>|<rx>|32`.
- `checkHardwareReconnect(now)`: If `!m_hardware->isConnected()`, attempts `initialize()` every `5s`.
- `syncPowerPreset()`: Detects `m_ipcServer->getCurrentPreset() != m_lastPreset` and sends a 7-byte `CONTROL_OPCODE::SET_MODE` frame over USB.
- `pumpAdapterToUsb(debugLoop)`: Reads up to `20` frames (`>= 14` bytes), rejects frames `> 2048` bytes, encodes via `m_frameCodec.encodeDataFrame`, increments `txPackets`, broadcasts telemetry, sends via USB, and releases packet.
- `pumpUsbToAdapter(debugLoop)`: Reads up to `20` USB chunks, passes each chunk to `m_frameCodec.feedBytes(..., &BRIDGE_ENGINE::onUsbFrameDecoded, this)`.
- `onUsbFrameDecoded(frame, userData)`: Static C-style callback forwarding `PACKET_TYPE::DATA` payloads to `m_adapter->sendPacket(...)`, incrementing `rxPackets`, and broadcasting telemetry.
- `getPollSleepUs(preset)`: Returns `0` (`PERFORMANCE`), `100` (`BALANCED`), or `1000` (`BATTERY`).
- `startWatchdog` / `stopWatchdog` / `watchdogLoop` / `stageName`: Background thread printing `[WATCHDOG] stage=...` every `1s`.

---

## 3. Process Entrypoint (`common/src/main.cpp`)

### Implementation
- Global `G_ENGINE_INSTANCE` holds the active `BRIDGE_ENGINE*` for `static void handle_shutdown_signal()`.
- `main()` fetches `PLATFORM_UTILS::getDefaultConfig()`, constructs IPC/hardware/adapter via `platform_factory.h`, binds `BRIDGE_ENGINE`, registers `&handle_shutdown_signal`, calls `engine.initialize()` and `engine.run()`, and clears `G_ENGINE_INSTANCE` before exit.

> For deferred engine improvements, see [pending_improvements.md](../pending_improvements.md).
