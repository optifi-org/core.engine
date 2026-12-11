/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include "hardware/i_hardware.h"

class MOCK_HARDWARE : public I_HARDWARE {
public:
    MOCK_HARDWARE() = default;
    ~MOCK_HARDWARE() override = default;

    bool initialize() override;
    void sendPacket(const uint8_t* data, uint32_t size) override;
    int readPacket(uint8_t* buffer, uint32_t maxSize) override;
    bool isConnected() const override;
    void disconnect() override;

private:
    bool m_connected = false;
};
