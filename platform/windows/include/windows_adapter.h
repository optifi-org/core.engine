/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstdint>
#include "adapter/i_adapter.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include "wintun_api.h"

class WINDOWS_ADAPTER : public I_ADAPTER {
public:
    explicit WINDOWS_ADAPTER(const char* name);
    ~WINDOWS_ADAPTER() override;

    OPTIFI_NON_COPYABLE(WINDOWS_ADAPTER);

    bool initialize() override;
    bool startSession(uint32_t bufferSize) override;
    void shutdown() override;
    uint8_t* readPacket(uint32_t* outPacketSize) override;
    void releasePacket(const uint8_t* packet) override;
    bool sendPacket(const uint8_t* packet, uint32_t packetSize) override;

private:
    void configureNetwork() const;
    void cleanupNetwork() const;
    static bool runSystemCommand(const char* command);
    static bool runPowershellCommand(const char* script);

    wchar_t m_name[128]{};
    WINTUN_API m_wintun;
    WINTUN_ADAPTER_HANDLE m_adapter = nullptr;
    WINTUN_SESSION_HANDLE m_session = nullptr;
    HANDLE m_waitEvent = nullptr;
    bool m_networkConfigured = false;
    uint8_t m_rxFrame[OPTIFI_IO_BUFFER_SIZE]{};
};
