<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# Linux Platform Implementation

> Covers [linux_adapter.h](../../platform/linux/include/linux_adapter.h), [linux_adapter.cpp](../../platform/linux/src/linux_adapter.cpp), [linux_ipc_server.h](../../platform/linux/include/linux_ipc_server.h), [linux_ipc_server.cpp](../../platform/linux/src/linux_ipc_server.cpp), [linux_platform_utils.cpp](../../platform/linux/src/linux_platform_utils.cpp), and [linux_factory.cpp](../../platform/linux/src/linux_factory.cpp).

---

## 1. `LINUX_ADAPTER` (`linux_adapter.h` / `linux_adapter.cpp`)

### Core Understanding
On Linux, the kernel Universal TUN/TAP driver (`/dev/net/tun`) exposes virtual Layer-2 Ethernet frames when configured with `IFF_TAP | IFF_NO_PI`. Because Linux operates natively at Layer 2 (`14`-byte Ethernet header + payload), frames read from `optifi0` can be forwarded directly into `OPTI` USB frames without header translation.

### Why It Was Implemented
Isolates POSIX `open`/`ioctl`/`poll`/`read`/`write` and `iproute2`/`ethtool` interface provisioning behind `I_ADAPTER`.

### Methods & Internal Helpers

| Symbol | Implementation Details |
| :--- | :--- |
| `LINUX_ADAPTER(name)` | Copies `name` into `char m_name[IFNAMSIZ]` (`IFNAMSIZ = 16`). |
| `~LINUX_ADAPTER()` | Calls `shutdown()` to guarantee `m_fd` cleanup. |
| `initialize()` | Opens `/dev/net/tun` (`O_RDWR`), configures `struct ifreq` (`IFF_TAP \| IFF_NO_PI`), invokes `ioctl(m_fd, TUNSETIFF, ...)`, and calls `configureInterface()`. |
| `startSession(bufferSize)` | Allocates `std::unique_ptr<uint8_t[]> m_buffer` of `bufferSize` (`0x100000` bytes). |
| `shutdown()` | Closes `m_fd` if `>= 0` and resets `m_fd = -1` (fixed from earlier `PlatformLinux.cpp` where `m_fd` stayed non-negative). |
| `readPacket(outPacketSize)` | Polls `m_fd` (`POLLIN`, `1ms` timeout); reads up to `m_bufferSize` into `m_buffer` and returns pointer. |
| `releasePacket(packet)` | No-op (`OPTIFI_UNUSED`) because `m_buffer` is reused across reads. |
| `sendPacket(packet, packetSize)` | Writes raw Ethernet frame directly to `m_fd`. |
| `configureInterface()` | Executes `ip addr flush`, `ip link set up`, `mtu 1500`, `address 02:00:00:13:37:00`, `ip addr add 10.137.137.1/24`, `ethtool -K tx off`, `ip route replace default via 10.137.137.2 metric 100 onlink`, and `8.8.8.8/32`. |
| `runNetCommand(cmd)` | Executes `std::system(cmd)` for interface setup commands. |

---

## 2. `LINUX_IPC_SERVER` (`linux_ipc_server.h` / `linux_ipc_server.cpp`)

### Core Understanding
Provides a non-blocking Unix domain stream socket server (`/tmp/optifi.sock`) so the unprivileged desktop GUI can send preset commands and receive telemetry.

### Methods
- `startListening()`: Sets `m_running = true` and launches `serverLoop()` on `m_thread`.
- `stopListening()`: Sets `m_running = false`, calls `shutdown(m_serverFd, SHUT_RDWR)` + `close(m_serverFd)`, joins `m_thread`, and `unlink(m_path)`.
- `serverLoop()`: Creates `AF_UNIX` `SOCK_STREAM` socket, `unlink`s stale path, binds, sets `chmod(..., 0666)`, `listen(..., 1)`, polls (`500ms`) for `accept()`, and delegates to `handleClient(cli)`.
- `handleClient(clientFd)`: Polls (`100ms`), reads into `char buf[128]`, parses with `IPC_CODEC::parseCommand()`, and updates atomic `m_preset` / `m_pendingScan`.
- `broadcastTelemetry(cpuCostUs, packetSizeBytes)`: Formats via `IPC_CODEC::formatTelemetry()` and sends with `MSG_NOSIGNAL` (prevents `SIGPIPE` crash if GUI disconnects).
- `broadcastMessage(msg)`: Formats via `IPC_CODEC::formatMessage()` and writes to `m_clientFd`.

---

## 3. `linux_platform_utils.cpp` & `linux_factory.cpp`

- `G_LINUX_SHUTDOWN_CALLBACK`: Global `SHUTDOWN_CALLBACK_FN` pointer invoked by `static void linux_signal_handler(int sig)`.
- `PLATFORM_UTILS::setupSignalHandler`: Registers `SIGINT`, `SIGTERM`, and ignores `SIGPIPE`.
- `PLATFORM_UTILS::getDefaultConfig`: Returns `/tmp/optifi.sock`, `optifi0`, `10.137.137.1`, `10.137.137.2`, `255.255.255.0`.
- `PLATFORM_UTILS::configureUsbDevice`: Calls `libusb_reset_device` and `libusb_set_auto_detach_kernel_driver(handle, 1)` so kernel drivers do not hold the vendor interface.
- `create_adapter`, `create_ipc_server`, `create_hardware`: Instantiate `LINUX_ADAPTER`, `LINUX_IPC_SERVER`, and `USB_HARDWARE`.

> For Linux-specific pending improvements, see [pending_improvements.md](../pending_improvements.md).
