/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <net/if.h>
#include "adapter/i_adapter.h"
#include "config/optifi_macros.h"

class LINUX_ADAPTER : public I_ADAPTER {
public:
    explicit LINUX_ADAPTER(const char* name);
    ~LINUX_ADAPTER() override;

    OPTIFI_NON_COPYABLE(LINUX_ADAPTER);

    bool initialize() override;
    bool startSession(uint32_t bufferSize) override;
    void maintainSession() override;
    void shutdown() override;
    uint8_t* readPacket(uint32_t* outPacketSize) override;
    void releasePacket(const uint8_t* packet) override;
    bool sendPacket(const uint8_t* packet, uint32_t packetSize) override;

private:
    static constexpr size_t MAX_SAVED_ROUTES = 4;
    static constexpr size_t ROUTE_LINE_LEN = 256;

    void backupDefaultRoutes();
    void configureInterface();
    void ensureDailyDriverDns(bool forceConfigure);
    void cleanupNetworkState();
    static bool fileContains(const char* path, const char* needle);
    static void runNetCommand(const char* cmd);
    static void formatPrivilegedCmd(char* outBuf, size_t outCap, const char* rawCmd);

    char m_name[IFNAMSIZ]{};
    int m_fd = -1;
    bool m_networkConfigured = false;
    bool m_usingSystemdResolved = false;
    char m_savedDefaultRoutes[MAX_SAVED_ROUTES][ROUTE_LINE_LEN]{};
    size_t m_savedRouteCount = 0;
    std::unique_ptr<uint8_t[]> m_buffer;
    uint32_t m_bufferSize = 0;
};
