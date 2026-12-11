<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# OptiFi Core Engine

The OptiFi Core Engine is a high-performance C++17 system daemon that bridges local host network traffic over USB to the ESP32 hardware node.

## Documentation

- [Documentation Protocol](docs/DOC_PROTOCOL.md) — Standards for technical documentation across OptiFi repos
- [System Overview](docs/overview.md) — Core architecture, design conventions, and documentation map
- [Wire & IPC Protocols](docs/protocols/wire_and_ipc.md) — `OPTI` USB framing, IPC text contract, and network probing status
- Module References:
  - [Configuration & Macros](docs/modules/config_and_macros.md)
  - [Protocol & IPC Modules](docs/modules/protocol_and_ipc.md)
  - [Adapter, Hardware, Network & Telemetry](docs/modules/adapter_and_hardware.md)
  - [Engine Orchestration & Entrypoint](docs/modules/engine_and_entry.md)
- Platform References:
  - [Linux Platform](docs/platforms/linux.md)
  - [Windows Platform](docs/platforms/windows.md)
- [Refactoring Changelog](docs/changelog.md)
- [Pending Improvements & Deferred Fixes](docs/pending_improvements.md)
- OS Build Guides: [Ubuntu / Debian](docs/UBUNTU.md) | [Arch Linux](docs/ARCH.md) | [Windows](docs/WINDOWS.md)
