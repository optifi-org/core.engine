<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Protocol & IPC Modules

> Covers [opti_protocol.h](../../common/include/protocol/opti_protocol.h), [opti_protocol.cpp](../../common/src/protocol/opti_protocol.cpp), [i_ipc_server.h](../../common/include/ipc/i_ipc_server.h), [ipc_protocol.h](../../common/include/ipc/ipc_protocol.h), and [ipc_protocol.cpp](../../common/src/ipc/ipc_protocol.cpp).

---

## 1. `OPTI_FRAME_CODEC` (`opti_protocol.h` / `opti_protocol.cpp`)

### Core Understanding
Implements binary framing and stateful stream deframing for the `OPTI` USB transport protocol.

### Why It Was Implemented
In the original `main.cpp`, header assembly was written inline inside the OS->USB loop and RX reassembly used function-local `static` variables (`static RxState`, `static reassemblyBuffer[2048]`). Moving both into `OPTI_FRAME_CODEC` makes the parser re-entrant, object-scoped, and unit-testable without `std::vector` or `std::function`.

### Types & Methods

| Symbol | Kind | Signature / Purpose |
| :--- | :--- | :--- |
| `PACKET_TYPE` | `enum class` (`uint8_t`) | `DATA = OPTIFI_PKT_DATA (0x00)`, `CONTROL = OPTIFI_PKT_CONTROL (0x01)`. |
| `CONTROL_OPCODE` | `enum class` (`uint8_t`) | `SET_MODE = OPTIFI_CTRL_SET_MODE (0x12)`. |
| `RX_STATE` | `enum class` (`uint8_t`) | Parser states: `M0`, `M1`, `M2`, `M3`, `TYPE`, `LEN_LO`, `LEN_HI`, `PAYLOAD`. |
| `DECODED_FRAME` | `struct` | Holds `{ PACKET_TYPE type; const uint8_t* payload; uint16_t length; }` passed to callback. |
| `FRAME_CALLBACK_FN` | Function pointer alias | `void (*)(const DECODED_FRAME* frame, void* userData)` — zero-allocation callback replacing `std::function`. |
| `encodeDataFrame` | Method | Validates pointers and `7 + length <= outCapacity`; writes `'O','P','T','I'`, `DATA`, LE `length`, and copies `payload`. Returns total bytes or `0`. |
| `encodeControlFrame` | Method | Validates `outCapacity >= 7`; writes `'O','P','T','I'`, `CONTROL`, `opcode`, `value`. Returns `7` or `0`. |
| `feedBytes` | Method | Consumes arbitrary `data[0..length)` chunks through `m_rxState`; drops frames with `length == 0` or `length > 2048`; invokes `callback(&frame, userData)` and calls `reset()` on completion. |
| `reset` | Method | Resets `m_rxState = RX_STATE::M0`, `m_pendingType = 0`, `m_expectedRxLen = 0`, `m_currentRxLen = 0`. |

### Implementation Note (Bug Fixed During Refactoring)
During unit testing, feeding `0xAA, 0xBB, 'O'` immediately before `'O','P','T','I'` exposed a resync defect from the original `main.cpp`: when `m_rxState` was in `M1`/`M2`/`M3` and saw `'O'`, it transitioned to `M0` instead of `M1`, dropping the start of the valid magic header. `feedBytes` now transitions to `M1` whenever `'O'` is encountered in `M1`, `M2`, or `M3`.

---

## 2. `I_IPC_SERVER` & `IPC_CODEC` (`i_ipc_server.h` / `ipc_protocol.h` / `ipc_protocol.cpp`)

### Core Understanding
Defines the abstract IPC server interface used by `BRIDGE_ENGINE` and the shared text codec used by both Linux and Windows IPC implementations.

### Why It Was Implemented
`LinuxIpcServer` and `WindowsIpcServer` previously duplicated command substring checks and `"TELEMETRY|..."` / `"MSG|..."` `std::string` concatenations. Extracting `IPC_CODEC` guarantees identical protocol formatting on both OSes without heap-allocating `std::string` objects on every packet.

### Types & Methods

| Symbol | Kind | Signature / Purpose |
| :--- | :--- | :--- |
| `DRIVER_PRESET` | `enum class` (`uint8_t`) | `PERFORMANCE = 0`, `BATTERY = 1`, `BALANCED = 2`. |
| `I_IPC_SERVER` | Abstract class | Interface: `startListening()`, `stopListening()`, `getCurrentPreset()`, `hasPendingScan()`, `clearPendingScan()`, `broadcastTelemetry(cpuCostUs, packetSizeBytes)`, `broadcastMessage(msg)`. |
| `IPC_COMMAND_TYPE` | `enum class` (`uint8_t`) | `NONE = 0`, `SET_PRESET`, `SCAN_WIFI`. |
| `IPC_COMMAND` | `struct` | `{ IPC_COMMAND_TYPE type; DRIVER_PRESET preset; }`. |
| `IPC_CODEC::parseCommand` | Static method | Matches `SET_BATTERY`, `SET_PERFORMANCE`, `SET_BALANCED`, `SCAN_WIFI` via `std::strstr(rawCmd, ...)` and populates `outCmd`. |
| `IPC_CODEC::formatTelemetry` | Static method | Formats `"TELEMETRY|<bytes>|<usec>\n"` into `outBuf` via `std::snprintf`. |
| `IPC_CODEC::formatMessage` | Static method | Formats `"MSG|<msg>\n"` into `outBuf` via `std::snprintf`. |
| `IPC_CODEC::formatBridgeStats` | Static method | Formats `"BRIDGE_STATS|<tx>|<rx>|<credits>"` into `outBuf` via `std::snprintf`. |

> For protocol/IPC backlog items, see [pending_improvements.md](../pending_improvements.md).
