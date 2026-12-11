/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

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
    void shutdown() override;
    uint8_t* readPacket(uint32_t* outPacketSize) override;
    void releasePacket(const uint8_t* packet) override;
    bool sendPacket(const uint8_t* packet, uint32_t packetSize) override;

private:
    void configureInterface() const;
    static void runNetCommand(const char* cmd);

    char m_name[IFNAMSIZ]{};
    int m_fd = -1;
    std::unique_ptr<uint8_t[]> m_buffer;
    uint32_t m_bufferSize = 0;
};
