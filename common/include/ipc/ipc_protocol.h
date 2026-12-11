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
