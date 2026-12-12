/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include "hardware/i_hardware.h"
#include "config/optifi_macros.h"
#include <atomic>
#ifdef _WIN32
#include <winsock2.h>
#endif
#include <libusb-1.0/libusb.h>
#include <mutex>

class USB_HARDWARE : public I_HARDWARE {
public:
    USB_HARDWARE(uint16_t vid, uint16_t pid, uint8_t outEndpoint, uint8_t inEndpoint);
    ~USB_HARDWARE() override;

    OPTIFI_NON_COPYABLE(USB_HARDWARE);

    bool initialize() override;
    void sendPacket(const uint8_t* data, uint32_t size) override;
    int readPacket(uint8_t* buffer, uint32_t maxSize) override;
    bool isConnected() const override;
    void disconnect() override;

private:
    uint16_t m_vid;
    uint16_t m_pid;
    uint8_t m_outEndpoint;
    uint8_t m_inEndpoint;
    libusb_context* m_ctx;
    std::atomic<libusb_device_handle*> m_handle;
    std::atomic<bool> m_linkHealthy{false};
    std::mutex m_mutex;
};
