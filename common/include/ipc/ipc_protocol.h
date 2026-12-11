/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include "ipc/i_ipc_server.h"

enum class IPC_COMMAND_TYPE : uint8_t {
    NONE = 0,
    SET_PRESET,
    SCAN_WIFI
};

struct IPC_COMMAND {
    IPC_COMMAND_TYPE type;
    DRIVER_PRESET preset;
};

class IPC_CODEC {
public:
    static bool parseCommand(const char* rawCmd, IPC_COMMAND* outCmd);

    static int formatTelemetry(char* outBuf,
                               size_t outCap,
                               uint64_t cpuCostUs,
                               size_t packetSizeBytes);

    static int formatMessage(char* outBuf,
                             size_t outCap,
                             const char* msg);

    static int formatBridgeStats(char* outBuf,
                                 size_t outCap,
                                 uint64_t txPackets,
                                 uint64_t rxPackets,
                                 uint32_t credits);
};
