<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Wire & IPC Protocols

> Defines the byte-level USB framing contract between `core/engine` and `firmware/esp32-s3`, and the line-delimited IPC contract between `core/engine` and `app/react-tauri` / `app/rust`. For open protocol gaps and mismatches, see [pending_improvements.md](../pending_improvements.md).

---

## 1. USB `OPTI` Framing Protocol (`core/engine` <-> `firmware/esp32-s3`)

### Core Understanding
USB bulk transfers (`libusb_bulk_transfer` / TinyUSB vendor endpoints) deliver arbitrary byte chunks—multiple network packets can arrive coalesced in one USB read, or a single Ethernet frame can split across multiple 64-byte USB packets. A framing header delimits packet boundaries reliably.

### Frame Layout (`OPTIFI_HEADER_SIZE = 7` bytes)

#### Data Frame (`OPTIFI_PKT_DATA = 0x00`) `[ACTIVE]`
| Offset | Size | Field | Value / Encoding | Validation |
| :--- | :--- | :--- | :--- | :--- |
| `0..3` | 4 B | Magic | `'O'`, `'P'`, `'T'`, `'I'` (`OPTIFI_MAGIC_B0..B3`) | Synchronizes stream |
| `4` | 1 B | Type | `0x00` (`PACKET_TYPE::DATA`) | Dispatches payload to `I_ADAPTER::sendPacket` |
| `5..6` | 2 B | Length | Little-endian `uint16_t` (`OPTIFI_PACK_U16_LE`) | Must satisfy `1 <= length <= 2048` (`OPTIFI_MAX_PAYLOAD_SIZE`) |
| `7..7+N-1` | `N` B | Payload | Raw Layer-2 Ethernet frame | OS->USB path requires `size >= 14` (`OPTIFI_MIN_ETH_FRAME_SIZE`) |

#### Control Frame (`OPTIFI_PKT_CONTROL = 0x01`) `[ACTIVE for SET_MODE]`
| Offset | Size | Field | Value / Encoding | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `0..3` | 4 B | Magic | `'O'`, `'P'`, `'T'`, `'I'` | Verified by TinyUSB RX state machine |
| `4` | 1 B | Type | `0x01` (`PACKET_TYPE::CONTROL`) | Fixed 7-byte control packet |
| `5` | 1 B | Opcode | `0x12` (`OPTIFI_CTRL_SET_MODE`) | Dispatches `esp_wifi_set_ps(...)` on `firmware/esp32-s3` |
| `6` | 1 B | Value | `DRIVER_PRESET` (`0`, `1`, `2`) | Power mode value |

### RX Stream Resynchronization State Machine

```mermaid
stateDiagram-v2
    [*] --> M0
    M0 --> M1 : byte == 'O'
    M1 --> M2 : byte == 'P'
    M1 --> M1 : byte == 'O'
    M1 --> M0 : other
    M2 --> M3 : byte == 'T'
    M2 --> M1 : byte == 'O'
    M2 --> M0 : other
    M3 --> TYPE : byte == 'I'
    M3 --> M1 : byte == 'O'
    M3 --> M0 : other
    TYPE --> LEN_LO : record m_pendingType
    LEN_LO --> LEN_HI : low 8 bits
    LEN_HI --> M0 : len == 0 or len > 2048
    LEN_HI --> PAYLOAD : 1 <= len <= 2048
    PAYLOAD --> PAYLOAD : copy chunk
    PAYLOAD --> M0 : invoke callback and reset()
```

---

## 2. IPC Text Protocol (`core/engine` <-> `app/react-tauri` & `app/rust`)

### Transport Endpoints
- **Linux**: Unix Domain Stream Socket (`AF_UNIX`, `SOCK_STREAM`) at `/tmp/optifi.sock` (`OPTIFI_LINUX_IPC_PATH`), `chmod 0666`.
- **Windows**: Named Pipe (`CreateNamedPipeA`, `PIPE_ACCESS_DUPLEX | PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE`) at `\\.\pipe\OptiFiCommandPipe` (`OPTIFI_WIN_IPC_PATH`).

### Message Catalog

| Direction | Line Format | Status | Handler |
| :--- | :--- | :--- | :--- |
| `app -> core` | `SET_PERFORMANCE\n` | `[ACTIVE]` | Sets `DRIVER_PRESET::PERFORMANCE` (`0 us` idle poll) |
| `app -> core` | `SET_BALANCED\n` | `[ACTIVE]` | Sets `DRIVER_PRESET::BALANCED` (`100 us` idle poll) |
| `app -> core` | `SET_BATTERY\n` | `[ACTIVE]` | Sets `DRIVER_PRESET::BATTERY` (`1000 us` idle poll) |
| `app -> core` | `SCAN_WIFI\n` | `[PARTIAL]` | Sets `m_pendingScan = true` in IPC server |
| `core -> app` | `TELEMETRY\|<bytes>\|<usec>\n` | `[ACTIVE]` | Emitted per packet |
| `core -> app` | `MSG\|BRIDGE_STATS\|<tx>\|<rx>\|<credits>\n` | `[ACTIVE]` | Emitted every `1s` |
| `core -> app` | `MSG\|WIFI_LIST\|<csv>\n` | `[RESERVED]` | Consumed by desktop apps when implemented |

---

## 3. Network Probing Status

Neither `core/engine` nor `firmware/esp32-s3` actively probes or scans networks today. `core/engine` configures static interface addresses (`10.137.137.1/24`), gateway (`10.137.137.2`), and diagnostic host route (`8.8.8.8/32`) directly during adapter initialization.
