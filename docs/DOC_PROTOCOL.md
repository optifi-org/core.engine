<!--
Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
-->
# OptiFi Documentation Protocol

This standard defines the structure, tone, and maintenance rules for technical documentation across all OptiFi repositories (`core/engine`, `app/react-tauri`, `app/rust`, `firmware/esp32-s3`).

---

## 1. Core Documentation Principles

1. **Modular Concern Separation**: Documentation must mirror the modularity of the codebase. Never place an entire repository's reference into a single monolithic file. Separate system overview, wire/IPC protocols, module references, platform drivers, pending improvements, and change logs into dedicated files under `docs/`.
2. **Design Rationale First**: Every implemented module, class, macro, and function group must explain:
   - **Core Understanding**: The underlying OS, networking, USB, or concurrency concept it implements.
   - **Why It Was Implemented**: The specific architectural bottleneck, privilege boundary, or portability problem it solves.
   - **Implementation & Usage**: Exact symbol signatures, parameters, internal state/memory behavior, thread-safety guarantees, and call sites.
3. **Separate Implementation From Pending Work**: Implementation reference docs (`overview.md`, `protocols/*`, `modules/*`, `platforms/*`) must describe **what is implemented today**. All open technical debt, unimplemented stubs, protocol mismatches, and future optimization tasks belong exclusively in `docs/pending_improvements.md`.
4. **Ground-Truth Accuracy**:
   - Reference only verified file paths, symbol names, constants, wire layouts, and test/build commands present in the repository.
   - State the exact verification scope (platform, build flags, hardware vs. unit-test mocks).
5. **Cross-Repo Naming**: Always refer to sibling repositories by their hierarchical project names (`core/engine`, `app/react-tauri`, `app/rust`, `firmware/esp32-s3`) rather than relative filesystem paths like `../frontend`.
6. **Professional Technical Tone**: Write clear, formal engineering documentation suitable for onboarding and long-term maintenance.
7. **Co-Evolution With Code**: Any refactor, new constant, protocol change, or bug fix must update the corresponding `docs/` module file, update `docs/pending_improvements.md` if an item is resolved or newly discovered, and append an entry to `docs/changelog.md`.

---

## 2. Standard `docs/` Folder Hierarchy

### Systems / Daemon Repositories (`core/engine`)
```text
docs/
├── DOC_PROTOCOL.md              # Documentation standard
├── overview.md                  # System architecture, design rules, and runtime flow
├── pending_improvements.md      # Deferred fixes, stubbed flows, and planned optimizations
├── changelog.md                 # Refactoring history and verification status
├── protocols/
│   └── wire_and_ipc.md          # USB OPTI framing and IPC command/telemetry contracts
├── modules/
│   ├── config_and_macros.md     # Constants and preprocessor macros
│   ├── engine_and_entry.md      # Main loop orchestration and process entrypoint
│   ├── protocol_and_ipc.md      # Frame codec and IPC server/codec abstractions
│   └── adapter_and_hardware.md  # Virtual NIC, USB transport, packet inspection, profiler
├── platforms/
│   ├── linux.md                 # Linux TUN/TAP, Unix socket IPC, signal/USB hooks
│   └── windows.md               # Wintun API, L2/L3 Ethernet shim, Named Pipe IPC
├── ARCH.md                      # Arch Linux build and run guide
├── UBUNTU.md                    # Ubuntu/Debian build and run guide
└── WINDOWS.md                   # Windows build and run guide
```

### Desktop GUI Repositories (`app/react-tauri`, `app/rust`)
```text
docs/
├── DOC_PROTOCOL.md              # Documentation standard
├── overview.md                  # Application architecture and privilege isolation
├── pending_improvements.md      # Deferred fixes and future UI/transport enhancements
├── changelog.md                 # Rework log and verification status
├── protocols/
│   └── ipc_and_events.md        # Host IPC and internal event/state contracts
├── ...                          # Concern-specific module docs (backend/, ui/, modules/)
├── ARCH.md                      # Arch Linux setup guide
├── UBUNTU.md                    # Ubuntu/Debian setup guide
└── WINDOWS.md                   # Windows setup guide
```

---

## 3. Formatting & Linking Rules

- **Relative Links**: Use relative markdown links inside `docs/` (e.g., `[bridge_engine.h](../common/include/engine/bridge_engine.h)` from `docs/` or `../../common/...` from subdirectories).
- **Exact Symbol Casing**:
  - `core/engine` (C++17): `ALL_CAPS_WITH_UNDERSCORE` for types, enums, macros, and globals; `camelCase` for class methods and variables; `snake_case` for independent functions and file names.
  - `app/react-tauri` & `app/rust` (Rust): `PascalCase` for types/traits/enums; `SCREAMING_SNAKE_CASE` for constants; `snake_case` for functions and files.
  - `app/react-tauri` (TypeScript/React): `PascalCase` for components/types; `camelCase` for hooks/functions/variables; `SCREAMING_SNAKE_CASE` for constants; `snake_case` for file names.
- **Mermaid Diagrams**: Use `flowchart LR`, `flowchart TD`, `sequenceDiagram`, or `stateDiagram-v2`. Quote node labels containing parentheses, slashes, or special characters, and avoid HTML tags inside labels.
