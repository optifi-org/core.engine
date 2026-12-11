<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Configuration Constants & Preprocessor Macros

> Covers [optifi_macros.h](../../common/include/config/optifi_macros.h) and [engine_constants.h](../../common/include/config/engine_constants.h).

---

## 1. Preprocessor Macros (`optifi_macros.h`)

### Core Understanding
Macros in C++ perform zero-overhead compile-time text substitution for bit packing, compiler warning suppression, class copy-control, and formatted logging.

### Why It Was Implemented
1. **Hot-Path Logging**: Replaces `<iostream>` (`std::cout << ... << std::endl`), which flushes stdout and incurs locale/stream formatting overhead on every packet/status line.
2. **Endianness Clarity**: Bitwise shifts for 16-bit LE (`OPTI` length) and 16-bit BE (Ethernet `EtherType`) were previously repeated inline across `main.cpp` and `PlatformWindows.cpp`.
3. **Resource Safety**: Interface implementations owning file descriptors, `HANDLE`s, `HMODULE`s, `std::thread`s, and `libusb_device_handle*` must not be implicitly copied.

### Macro Reference

| Macro | Expansion / Signature | Purpose & Usage |
| :--- | :--- | :--- |
| `OPTIFI_UNUSED(x)` | `((void)(x))` | Suppresses `-Wunused-parameter` on interface stubs (`MOCK_HARDWARE`, `releasePacket`, `configureUsbDevice` on Windows). |
| `OPTIFI_ARRAY_LEN(arr)` | `(sizeof(arr) / sizeof((arr)[0]))` | Computes fixed C-array element count safely (used in `WINDOWS_ADAPTER` wide-string conversion). |
| `OPTIFI_PACK_U16_LE(buf, val)` | `buf[0] = val & 0xFF; buf[1] = (val >> 8) & 0xFF` | Packs little-endian 16-bit payload length in `OPTI_FRAME_CODEC::encodeDataFrame`. |
| `OPTIFI_READ_U16_LE(buf)` | `(uint16_t)buf[0] \| ((uint16_t)buf[1] << 8)` | Reads little-endian 16-bit unsigned integer from a byte buffer. |
| `OPTIFI_WRITE_U16_BE(buf, val)` | `buf[0] = (val >> 8) & 0xFF; buf[1] = val & 0xFF` | Writes big-endian 16-bit EtherType (`0x0800`/`0x86DD`) in `ETHERNET_FRAME_SHIM::wrapIpPacket`. |
| `OPTIFI_READ_U16_BE(buf)` | `((uint16_t)buf[0] << 8) \| buf[1]` | Reads big-endian 16-bit EtherType in `ETHERNET_FRAME_SHIM::unwrapEthernetFrame`. |
| `OPTIFI_LOG_INFO(tag, fmt, ...)` | `std::printf("[%s] " fmt "\n", ...)` | Standard info log line with `[TAG]` prefix. |
| `OPTIFI_LOG_ERR(tag, fmt, ...)` | `std::fprintf(stderr, "[%s] " fmt "\n", ...)` | Error log line written to `stderr`. |
| `OPTIFI_NON_COPYABLE(ClassName)` | Deletes copy ctor & `operator=` | Applied to `USB_HARDWARE`, `BRIDGE_ENGINE`, `LINUX_ADAPTER`, `LINUX_IPC_SERVER`, `WINTUN_API`, `WINDOWS_ADAPTER`, `WINDOWS_IPC_SERVER`. |

---

## 2. Centralized Constants (`engine_constants.h`)

### Core Understanding
All magic bytes, USB descriptors, buffer capacities, timing thresholds, IP/MAC defaults, IPC strings, and log tags are declared once as `constexpr` constants rather than passed inline inside functions.

### Why It Was Implemented
Previously, `"10.137.137.1"`, `"10.137.137.2"`, `0x303A`, `0x4001`, `"SET_BATTERY"`, and buffer sizes were duplicated across 5+ files. Centralizing them enforces consistency across Linux, Windows, and unit tests.

### Constant Groups

| Group | Constants | Usage |
| :--- | :--- | :--- |
| **Protocol** | `OPTIFI_MAGIC_B0..B3`, `OPTIFI_HEADER_SIZE` (`7`), `OPTIFI_MAX_PAYLOAD_SIZE` (`2048`), `OPTIFI_IO_BUFFER_SIZE` (`4096`), `OPTIFI_MIN_ETH_FRAME_SIZE` (`14`), `OPTIFI_MAC_ADDR_LEN` (`6`), `OPTIFI_PKT_DATA` (`0x00`), `OPTIFI_PKT_CONTROL` (`0x01`), `OPTIFI_CTRL_SET_MODE` (`0x12`) | Used by `OPTI_FRAME_CODEC`, `BRIDGE_ENGINE`, and `ETHERNET_FRAME_SHIM`. |
| **USB** | `OPTIFI_USB_VID` (`0x303A`), `OPTIFI_USB_PID` (`0x4001`), `OPTIFI_USB_EP_OUT` (`0x01`), `OPTIFI_USB_EP_IN` (`0x81`), `OPTIFI_USB_INTERFACE_IDX` (`0`), `OPTIFI_USB_SEND_TIMEOUT_MS` (`10`), `OPTIFI_USB_READ_TIMEOUT_MS` (`5`) | Used by `linux_factory.cpp`, `windows_factory.cpp`, and `USB_HARDWARE`. |
| **Engine Loop** | `OPTIFI_SESSION_BUFFER_SIZE` (`0x100000` / 1 MiB), `OPTIFI_ADAPTER_READ_BATCH_LIMIT` (`20`), `OPTIFI_USB_READ_BATCH_LIMIT` (`20`), `OPTIFI_HW_RECONNECT_INTERVAL_SEC` (`5`), `OPTIFI_STATS_INTERVAL_SEC` (`1`), `OPTIFI_WATCHDOG_INTERVAL_SEC` (`1`), `OPTIFI_DEBUG_LOOP_LOG_LIMIT` (`5`), `OPTIFI_DUMMY_CPU_COST_US` (`50`), `OPTIFI_DEFAULT_CREDITS` (`32`) | Controls `BRIDGE_ENGINE` batching, timers, and stats broadcasts. |
| **Sleep Presets** | `OPTIFI_SLEEP_PERFORMANCE_US` (`0`), `OPTIFI_SLEEP_BATTERY_US` (`1000`), `OPTIFI_SLEEP_BALANCED_US` (`100`) | Controls `BRIDGE_ENGINE::getPollSleepUs`. |
| **Network Defaults** | `OPTIFI_STATIC_IP` (`10.137.137.1`), `OPTIFI_GATEWAY_IP` (`10.137.137.2`), `OPTIFI_SUBNET_MASK` (`255.255.255.0`), `OPTIFI_PREFIX_LEN` (`24`), `OPTIFI_ADAPTER_MTU` (`1500`), `OPTIFI_DIAG_ROUTE_IP` (`8.8.8.8/32`), `OPTIFI_DNS_SERVERS` (`1.1.1.1,8.8.8.8`), `OPTIFI_HOST_MAC_STR`, `OPTIFI_HOST_MAC`, `OPTIFI_USB_MAC`, `OPTIFI_ETH_TYPE_IPV4` (`0x0800`), `OPTIFI_ETH_TYPE_IPV6` (`0x86DD`) | Used by `PLATFORM_UTILS`, `LINUX_ADAPTER`, `WINDOWS_ADAPTER`, and `ETHERNET_FRAME_SHIM`. |
| **Platform Defaults** | `OPTIFI_LINUX_IPC_PATH`, `OPTIFI_LINUX_ADAPTER_NAME`, `OPTIFI_WIN_IPC_PATH`, `OPTIFI_WIN_ADAPTER_NAME`, `OPTIFI_WIN_TUNNEL_TYPE`, `OPTIFI_WINTUN_DLL_NAME` | Used by `PLATFORM_UTILS::getDefaultConfig()` and `WINTUN_API::load()`. |
| **IPC & Tags** | `OPTIFI_IPC_CMD_BUF_SIZE` (`128`), `OPTIFI_IPC_MSG_BUF_SIZE` (`256`), `OPTIFI_IPC_POLL_TIMEOUT_MS` (`500`), `OPTIFI_IPC_CLIENT_POLL_MS` (`100`), `OPTIFI_WIN_PIPE_BUF_SIZE` (`1024`), `OPTIFI_WIN_PIPE_IDLE_SLEEP_MS` (`10`), `OPTIFI_IPC_CMD_*`, `OPTIFI_IPC_PREFIX_*`, `OPTIFI_TAG_*` | Used by `IPC_CODEC`, IPC servers, and `OPTIFI_LOG_*`. |

> For planned config/macro enhancements, see [pending_improvements.md](../pending_improvements.md).
