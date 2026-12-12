/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstdint>

class I_ADAPTER {
public:
    virtual ~I_ADAPTER() = default;
    virtual bool initialize() = 0;
    virtual bool startSession(uint32_t bufferSize) = 0;
    virtual void maintainSession() {}
    virtual void shutdown() = 0;
    virtual uint8_t* readPacket(uint32_t* outPacketSize) = 0;
    virtual void releasePacket(const uint8_t* packet) = 0;
    virtual bool sendPacket(const uint8_t* packet, uint32_t packetSize) = 0;
};
