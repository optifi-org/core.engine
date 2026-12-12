/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "ipc/ipc_protocol.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include <cstdio>
#include <cstring>

static int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static bool decodeHexBounded(const char* hex, size_t hexLen, char* out, size_t outCap) {
    if (!out || outCap == 0) {
        return false;
    }
    out[0] = '\0';
    if (!hex || hexLen == 0) {
        return true;
    }
    if ((hexLen & 1U) != 0 || (hexLen / 2U) >= outCap) {
        return false;
    }
    for (size_t i = 0; i < hexLen; i += 2) {
        const int hi = hexNibble(hex[i]);
        const int lo = hexNibble(hex[i + 1]);
        if (hi < 0 || lo < 0) {
            out[0] = '\0';
            return false;
        }
        out[i / 2] = static_cast<char>((hi << 4) | lo);
    }
    out[hexLen / 2] = '\0';
    return true;
}

static size_t appendHex(char* dst, size_t cap, const char* src, size_t srcLen) {
    static constexpr char HEX[] = "0123456789abcdef";
    size_t pos = 0;
    for (size_t i = 0; i < srcLen && (pos + 2) < cap; i++) {
        const uint8_t b = static_cast<uint8_t>(src[i]);
        dst[pos++] = HEX[(b >> 4) & 0x0F];
        dst[pos++] = HEX[b & 0x0F];
    }
    if (cap > 0) {
        dst[pos] = '\0';
    }
    return pos;
}

bool IPC_CODEC::parseCommand(const char* rawCmd, IPC_COMMAND* outCmd) {
    if (!rawCmd || !outCmd) {
        return false;
    }
    std::memset(outCmd, 0, sizeof(*outCmd));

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
    if (std::strstr(rawCmd, OPTIFI_IPC_CMD_FORGET_WIFI) != nullptr) {
        outCmd->type = IPC_COMMAND_TYPE::FORGET_WIFI;
        return true;
    }
    if (std::strstr(rawCmd, OPTIFI_IPC_CMD_SHUTDOWN_BRIDGE) != nullptr) {
        outCmd->type = IPC_COMMAND_TYPE::SHUTDOWN_BRIDGE;
        return true;
    }

    const size_t tracePrefixLen = std::strlen(OPTIFI_IPC_CMD_SET_TRACE);
    if (std::strncmp(rawCmd, OPTIFI_IPC_CMD_SET_TRACE, tracePrefixLen) == 0 && rawCmd[tracePrefixLen] == '|') {
        outCmd->type = IPC_COMMAND_TYPE::SET_TRACE;
        outCmd->traceEnabled = (rawCmd[tracePrefixLen + 1] == '1');
        return true;
    }

    const size_t connPrefixLen = std::strlen(OPTIFI_IPC_CMD_CONNECT_WIFI);
    if (std::strncmp(rawCmd, OPTIFI_IPC_CMD_CONNECT_WIFI, connPrefixLen) == 0 && rawCmd[connPrefixLen] == '|') {
        const char* p1 = rawCmd + connPrefixLen + 1;
        const char* sep = std::strchr(p1, '|');
        if (sep != nullptr) {
            const char* p2 = sep + 1;
            size_t passHexLen = 0;
            while (p2[passHexLen] != '\0' && p2[passHexLen] != '\r' && p2[passHexLen] != '\n') {
                passHexLen++;
            }
            if (decodeHexBounded(p1, static_cast<size_t>(sep - p1), outCmd->ssid, sizeof(outCmd->ssid)) &&
                outCmd->ssid[0] != '\0' &&
                decodeHexBounded(p2, passHexLen, outCmd->password, sizeof(outCmd->password))) {
                outCmd->type = IPC_COMMAND_TYPE::CONNECT_WIFI;
                return true;
            }
        }
    }

    outCmd->type = IPC_COMMAND_TYPE::NONE;
    return false;
}

int IPC_CODEC::formatTelemetry(char* outBuf,
                               size_t outCap,
                               uint64_t cpuCostUs,
                               size_t packetSizeBytes,
                               uint64_t packetCount) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    if (packetCount <= 1) {
        return std::snprintf(outBuf,
                             outCap,
                             "%s|%zu|%llu\n",
                             OPTIFI_IPC_PREFIX_TELEMETRY,
                             packetSizeBytes,
                             static_cast<unsigned long long>(cpuCostUs));
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%zu|%llu|%llu\n",
                         OPTIFI_IPC_PREFIX_TELEMETRY,
                         packetSizeBytes,
                         static_cast<unsigned long long>(cpuCostUs),
                         static_cast<unsigned long long>(packetCount));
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

int IPC_CODEC::formatWifiStatus(char* outBuf,
                                size_t outCap,
                                bool connected,
                                const char* ssid,
                                const uint8_t ip[4],
                                int8_t rssi,
                                int16_t lastReason,
                                uint32_t fwRx,
                                uint32_t fwTx) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    char ipBuf[16];
    if (connected && ip) {
        std::snprintf(ipBuf, sizeof(ipBuf), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    } else {
        std::snprintf(ipBuf, sizeof(ipBuf), "0.0.0.0");
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%d|%s|%s|%d|%d|%lu|%lu",
                         OPTIFI_IPC_PREFIX_WIFI_STATUS,
                         connected ? 1 : 0,
                         ssid ? ssid : "",
                         ipBuf,
                         static_cast<int>(rssi),
                         static_cast<int>(lastReason),
                         static_cast<unsigned long>(fwRx),
                         static_cast<unsigned long>(fwTx));
}

int IPC_CODEC::formatWifiScan(char* outBuf,
                              size_t outCap,
                              const OPTIFI_BIN_SCAN_ENTRY* entries,
                              uint8_t count) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    int pos = std::snprintf(outBuf, outCap, "%s|%u|", OPTIFI_IPC_PREFIX_WIFI_SCAN, static_cast<unsigned int>(count));
    if (pos < 0 || static_cast<size_t>(pos) >= outCap) {
        return -1;
    }
    for (uint8_t i = 0; i < count && entries != nullptr; i++) {
        char ssidHex[68];
        const size_t slen = entries[i].ssidLen <= 32 ? entries[i].ssidLen : 32;
        appendHex(ssidHex, sizeof(ssidHex), entries[i].ssid, slen);
        const int n = std::snprintf(
            outBuf + pos,
            outCap - static_cast<size_t>(pos),
            "%s%d,%u,%u,%s",
            i > 0 ? ";" : "",
            static_cast<int>(entries[i].rssi),
            static_cast<unsigned int>(entries[i].channel),
            static_cast<unsigned int>(entries[i].authmode),
            ssidHex);
        if (n < 0 || static_cast<size_t>(pos + n) >= outCap) {
            break;
        }
        pos += n;
    }
    return pos;
}

int IPC_CODEC::formatEspSys(char* outBuf, size_t outCap, const OPTIFI_BIN_SYS_STATS& sys) {
    if (!outBuf || outCap == 0) {
        return -1;
    }
    return std::snprintf(outBuf,
                         outCap,
                         "%s|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u",
                         OPTIFI_IPC_PREFIX_ESP_SYS,
                         static_cast<unsigned int>(sys.intFree),
                         static_cast<unsigned int>(sys.intTotal),
                         static_cast<unsigned int>(sys.psramFree),
                         static_cast<unsigned int>(sys.psramTotal),
                         static_cast<unsigned int>(sys.appBytes),
                         static_cast<unsigned int>(sys.partBytes),
                         static_cast<unsigned int>(sys.flashBytes),
                         static_cast<unsigned int>(sys.intMinFree),
                         static_cast<unsigned int>(sys.intLargestBlk),
                         static_cast<unsigned int>(sys.dmaFree),
                         static_cast<unsigned int>(sys.psramMinFree),
                         static_cast<unsigned int>(sys.uptimeMs),
                         static_cast<unsigned int>(sys.cpuMhz),
                         static_cast<unsigned int>(sys.urxStackHwm),
                         static_cast<unsigned int>(sys.utxStackHwm),
                         static_cast<unsigned int>(sys.mainStackHwm),
                         static_cast<unsigned int>(sys.usbPoolFree),
                         static_cast<unsigned int>(sys.usbPoolTotal),
                         static_cast<unsigned int>(sys.natActive),
                         static_cast<unsigned int>(sys.poolDrops),
                         static_cast<unsigned int>(sys.powerMode),
                         static_cast<unsigned int>(sys.wifiChannel),
                         static_cast<unsigned int>(sys.credSource));
}

int IPC_CODEC::formatEspSys(char* outBuf,
                            size_t outCap,
                            uint32_t intFree,
                            uint32_t intTotal,
                            uint32_t psramFree,
                            uint32_t psramTotal,
                            uint32_t appBytes,
                            uint32_t partBytes,
                            uint32_t flashBytes) {
    OPTIFI_BIN_SYS_STATS sys{};
    sys.intFree = intFree;
    sys.intTotal = intTotal;
    sys.psramFree = psramFree;
    sys.psramTotal = psramTotal;
    sys.appBytes = appBytes;
    sys.partBytes = partBytes;
    sys.flashBytes = flashBytes;
    return formatEspSys(outBuf, outCap, sys);
}

void IPC_COMMAND_MAILBOX::processBuffer(const char* rawBuf, size_t len) {
    if (!rawBuf || len == 0) {
        return;
    }
    char lineBuf[OPTIFI_IPC_CMD_BUF_SIZE];
    size_t pos = 0;
    for (size_t i = 0; i <= len; i++) {
        const bool end = (i == len) || rawBuf[i] == '\n' || rawBuf[i] == '\r';
        if (!end) {
            if (pos + 1 < sizeof(lineBuf)) {
                lineBuf[pos++] = rawBuf[i];
            }
            continue;
        }
        if (pos == 0) {
            continue;
        }
        lineBuf[pos] = '\0';
        pos = 0;

        IPC_COMMAND cmd{};
        if (!IPC_CODEC::parseCommand(lineBuf, &cmd)) {
            continue;
        }
        if (cmd.type == IPC_COMMAND_TYPE::SET_PRESET) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Command: %s", lineBuf);
            m_preset.store(cmd.preset);
        } else if (cmd.type == IPC_COMMAND_TYPE::SCAN_WIFI) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Command: %s", lineBuf);
            m_pendingScan.store(true);
        } else if (cmd.type == IPC_COMMAND_TYPE::FORGET_WIFI) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Command: FORGET_WIFI");
            m_pendingForget.store(true);
        } else if (cmd.type == IPC_COMMAND_TYPE::CONNECT_WIFI) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Command: CONNECT_WIFI ssid='%s'", cmd.ssid);
            std::lock_guard<std::mutex> lock(m_wifiMutex);
            std::snprintf(m_pendingSsid, sizeof(m_pendingSsid), "%s", cmd.ssid);
            std::snprintf(m_pendingPass, sizeof(m_pendingPass), "%s", cmd.password);
            m_pendingWifiConnect = true;
        } else if (cmd.type == IPC_COMMAND_TYPE::SET_TRACE) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Command: SET_TRACE=%d", cmd.traceEnabled ? 1 : 0);
            m_traceEnabled.store(cmd.traceEnabled);
            m_traceDirty.store(true);
        } else if (cmd.type == IPC_COMMAND_TYPE::SHUTDOWN_BRIDGE) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Command: SHUTDOWN_BRIDGE");
            m_pendingShutdownBridge.store(true);
        }
    }
}

bool IPC_COMMAND_MAILBOX::popPendingTraceMode(bool* outEnabled) {
    if (!m_traceDirty.exchange(false)) {
        return false;
    }
    if (outEnabled) {
        *outEnabled = m_traceEnabled.load();
    }
    return true;
}

bool IPC_COMMAND_MAILBOX::popPendingWifiConnect(char* outSsid,
                                                size_t ssidCap,
                                                char* outPass,
                                                size_t passCap) {
    if (!outSsid || ssidCap == 0 || !outPass || passCap == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_wifiMutex);
    if (!m_pendingWifiConnect) {
        return false;
    }
    std::snprintf(outSsid, ssidCap, "%s", m_pendingSsid);
    std::snprintf(outPass, passCap, "%s", m_pendingPass);
    std::memset(m_pendingPass, 0, sizeof(m_pendingPass));
    m_pendingWifiConnect = false;
    return true;
}

bool IPC_COMMAND_MAILBOX::popPendingForgetWifi() {
    return m_pendingForget.exchange(false);
}

bool IPC_COMMAND_MAILBOX::popPendingShutdownBridge() {
    return m_pendingShutdownBridge.exchange(false);
}
