/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "ipc/ipc_protocol.h"
#include "config/engine_constants.h"
#include <cstdio>
#include <cstring>

bool IPC_CODEC::parseCommand(const char* rawCmd, IPC_COMMAND* outCmd) {
    if (!rawCmd || !outCmd) {
        return false;
    }

    if (std::strstr(rawCmd, OPTIFI_IPC_CMD_SET_BATTERY) != nullptr) {
        outCmd->type = IPC_COMMAND_TYPE::SET_PRESET;
        outCmd->preset = DRIVER_PRESET::BATTERY;
        return true;
    }
    if (std::strstr(rawCmd, OPTIFI_IPC_CMD_SET_PERFORMANCE) != nullptr) {
        outCmd->type = IPC_COMMAND_TYPE::SET_PRESET;
        outCmd->preset = DRIVER_PRESET::PERFORMANCE;
        return true;
    }
    if (std::strstr(rawCmd, OPTIFI_IPC_CMD_SET_BALANCED) != nullptr) {
        outCmd->type = IPC_COMMAND_TYPE::SET_PRESET;
        outCmd->preset = DRIVER_PRESET::BALANCED;
        return true;
    }
    if (std::strstr(rawCmd, OPTIFI_IPC_CMD_SCAN_WIFI) != nullptr) {
        outCmd->type = IPC_COMMAND_TYPE::SCAN_WIFI;
        outCmd->preset = DRIVER_PRESET::BALANCED;
        return true;
    }

    outCmd->type = IPC_COMMAND_TYPE::NONE;
    return false;
}

int IPC_CODEC::formatTelemetry(char* outBuf,
                               size_t outCap,
                               uint64_t cpuCostUs,
                               size_t packetSizeBytes) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%zu|%llu\n",
                         OPTIFI_IPC_PREFIX_TELEMETRY,
                         packetSizeBytes,
                         static_cast<unsigned long long>(cpuCostUs));
}

int IPC_CODEC::formatMessage(char* outBuf,
                             size_t outCap,
                             const char* msg) {
    if (!outBuf || outCap == 0 || !msg) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%s\n",
                         OPTIFI_IPC_PREFIX_MSG,
                         msg);
}

int IPC_CODEC::formatBridgeStats(char* outBuf,
                                 size_t outCap,
                                 uint64_t txPackets,
                                 uint64_t rxPackets,
                                 uint32_t credits) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%llu|%llu|%u",
                         OPTIFI_IPC_PREFIX_BRIDGE_STATS,
                         static_cast<unsigned long long>(txPackets),
                         static_cast<unsigned long long>(rxPackets),
                         credits);
}

int IPC_CODEC::formatPacketStats(char* outBuf,
                                 size_t outCap,
                                 uint64_t txBytes,
                                 uint64_t rxBytes,
                                 uint64_t arpPackets,
                                 uint64_t icmpPackets,
                                 uint64_t tcpPackets,
                                 uint64_t udpPackets,
                                 uint64_t dnsPackets,
                                 uint64_t ipv6Packets,
                                 uint64_t otherPackets,
                                 uint64_t droppedPackets,
                                 bool usbConnected) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%d",
                         OPTIFI_IPC_PREFIX_PKT_STATS,
                         static_cast<unsigned long long>(txBytes),
                         static_cast<unsigned long long>(rxBytes),
                         static_cast<unsigned long long>(arpPackets),
                         static_cast<unsigned long long>(icmpPackets),
                         static_cast<unsigned long long>(tcpPackets),
                         static_cast<unsigned long long>(udpPackets),
                         static_cast<unsigned long long>(dnsPackets),
                         static_cast<unsigned long long>(ipv6Packets),
                         static_cast<unsigned long long>(otherPackets),
                         static_cast<unsigned long long>(droppedPackets),
                         usbConnected ? 1 : 0);
}

int IPC_CODEC::formatPacketEvent(char* outBuf,
                                 size_t outCap,
                                 const char* direction,
                                 const char* proto,
                                 uint32_t bytes,
                                 uint16_t srcPort,
                                 uint16_t dstPort) {
    if (!outBuf || outCap == 0 || !direction || !proto) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%s|%s|%u|%u|%u",
                         OPTIFI_IPC_PREFIX_PKT_EVENT,
                         direction,
                         proto,
                         static_cast<unsigned int>(bytes),
                         static_cast<unsigned int>(srcPort),
                         static_cast<unsigned int>(dstPort));
}

int IPC_CODEC::formatHwStatus(char* outBuf, size_t outCap, bool usbConnected) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%d",
                         OPTIFI_IPC_PREFIX_HW_STATUS,
                         usbConnected ? 1 : 0);
}
