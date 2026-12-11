/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstdint>

class I_HARDWARE {
public:
    virtual ~I_HARDWARE() = default;
    virtual bool initialize() = 0;
    virtual void sendPacket(const uint8_t* data, uint32_t size) = 0;

    /**
     * @brief Reads a packet from the hardware.
     * @return Number of bytes read, or 0 if no data, or -1 on error.
     */
    virtual int readPacket(uint8_t* buffer, uint32_t maxSize) = 0;
    virtual bool isConnected() const = 0;
    virtual void disconnect() = 0;
};
