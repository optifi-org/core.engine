/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include "ipc/i_ipc_server.h"
#include "protocol/opti_protocol.h"

enum class IPC_COMMAND_TYPE : uint8_t {
    NONE = 0,
    SET_PRESET,
    SCAN_WIFI,
    CONNECT_WIFI,
    FORGET_WIFI,
    SET_TRACE,
    SHUTDOWN_BRIDGE
};

struct IPC_COMMAND {
    IPC_COMMAND_TYPE type;
    DRIVER_PRESET preset;
    bool traceEnabled;
    char ssid[33];
    char password[65];
};

class IPC_CODEC {
public:
    static bool parseCommand(const char* rawCmd, IPC_COMMAND* outCmd);

    static int formatTelemetry(char* outBuf,
                               size_t outCap,
                               uint64_t cpuCostUs,
                               size_t packetSizeBytes,
                               uint64_t packetCount = 1);

    static int formatMessage(char* outBuf,
                             size_t outCap,
                             const char* msg);

    static int formatBridgeStats(char* outBuf,
                                 size_t outCap,
                                 uint64_t txPackets,
                                 uint64_t rxPackets,
                                 uint32_t credits);

    static int formatPacketStats(char* outBuf,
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
                                 bool usbConnected);

    static int formatPacketEvent(char* outBuf,
                                 size_t outCap,
                                 const char* direction,
                                 const char* proto,
                                 uint32_t bytes,
                                 uint16_t srcPort,
                                 uint16_t dstPort);

    static int formatHwStatus(char* outBuf, size_t outCap, bool usbConnected);

    static int formatWifiStatus(char* outBuf,
                                size_t outCap,
                                bool connected,
                                const char* ssid,
                                const uint8_t ip[4],
                                int8_t rssi,
                                int16_t lastReason,
                                uint32_t fwRx,
                                uint32_t fwTx);

    static int formatWifiScan(char* outBuf,
                              size_t outCap,
                              const OPTIFI_BIN_SCAN_ENTRY* entries,
                              uint8_t count);

    static int formatEspSys(char* outBuf,
                            size_t outCap,
                            const OPTIFI_BIN_SYS_STATS& sys);

    static int formatEspSys(char* outBuf,
                            size_t outCap,
                            uint32_t intFree,
                            uint32_t intTotal,
                            uint32_t psramFree,
                            uint32_t psramTotal,
                            uint32_t appBytes,
                            uint32_t partBytes,
                            uint32_t flashBytes);
};

class IPC_COMMAND_MAILBOX {
public:
    void processBuffer(const char* rawBuf, size_t len);
    DRIVER_PRESET getCurrentPreset() const { return m_preset.load(); }
    bool hasPendingScan() const { return m_pendingScan.load(); }
    void clearPendingScan() { m_pendingScan.store(false); }
    bool popPendingWifiConnect(char* outSsid, size_t ssidCap, char* outPass, size_t passCap);
    bool popPendingForgetWifi();
    bool popPendingTraceMode(bool* outEnabled);
    bool popPendingShutdownBridge();

private:
    std::atomic<DRIVER_PRESET> m_preset{DRIVER_PRESET::BALANCED};
    std::atomic<bool> m_pendingScan{false};
    std::atomic<bool> m_pendingForget{false};
    std::atomic<bool> m_traceDirty{false};
    std::atomic<bool> m_traceEnabled{false};
    std::atomic<bool> m_pendingShutdownBridge{false};
    std::mutex m_wifiMutex;
    bool m_pendingWifiConnect = false;
    char m_pendingSsid[33]{};
    char m_pendingPass[65]{};
};
