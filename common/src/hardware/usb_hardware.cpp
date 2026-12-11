/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "hardware/usb_hardware.h"
#include "config/engine_constants.h"
#include "platform/platform_utils.h"

USB_HARDWARE::USB_HARDWARE(uint16_t vid, uint16_t pid, uint8_t outEndpoint, uint8_t inEndpoint)
    : m_vid(vid)
    , m_pid(pid)
    , m_outEndpoint(outEndpoint)
    , m_inEndpoint(inEndpoint)
    , m_ctx(nullptr)
    , m_handle(nullptr) {
}

USB_HARDWARE::~USB_HARDWARE() {
    disconnect();
}

bool USB_HARDWARE::initialize() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_handle) {
        return true;
    }

    if (!m_ctx) {
        const int res = libusb_init(&m_ctx);
        if (res < 0) {
            return false;
        }
    }

    m_handle = libusb_open_device_with_vid_pid(m_ctx, m_vid, m_pid);
    if (!m_handle) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                       "CRITICAL: Device %04x:%04x NOT FOUND on USB bus. (Check if ESP32 is in Download Mode)",
                       m_vid,
                       m_pid);
        return false;
    }

    PLATFORM_UTILS::configureUsbDevice(m_handle);

    OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Claiming interface %u (Vendor Data)...", OPTIFI_USB_INTERFACE_IDX);
    const int res = libusb_claim_interface(m_handle, OPTIFI_USB_INTERFACE_IDX);
    if (res < 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                       "CRITICAL: Failed to claim interface %u: %s",
                       OPTIFI_USB_INTERFACE_IDX,
                       libusb_error_name(res));
        libusb_close(m_handle);
        m_handle = nullptr;
        return false;
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_USB,
                    "SUCCESS: Connected to Hardware. OUT=0x%02x IN=0x%02x",
                    m_outEndpoint,
                    m_inEndpoint);
    return true;
}

void USB_HARDWARE::sendPacket(const uint8_t* data, uint32_t size) {
    if (!m_handle || !data) {
        return;
    }

    int transferred = 0;
    // Reduce timeout to 10ms to avoid stalling the engine loop
    const int res = libusb_bulk_transfer(m_handle,
                                         m_outEndpoint,
                                         const_cast<uint8_t*>(data),
                                         static_cast<int>(size),
                                         &transferred,
                                         OPTIFI_USB_SEND_TIMEOUT_MS);
    if (res < 0) {
        if (res != LIBUSB_ERROR_TIMEOUT) {
            OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                           "Bulk SEND error: %s (Size: %u)",
                           libusb_error_name(res),
                           size);
            if (res == LIBUSB_ERROR_NO_DEVICE || res == LIBUSB_ERROR_IO) {
                disconnect();
            }
        }
    } else if (transferred != static_cast<int>(size)) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                       "Partial SEND: requested %u, sent %d",
                       size,
                       transferred);
    }
}

int USB_HARDWARE::readPacket(uint8_t* buffer, uint32_t maxSize) {
    if (!m_handle || !buffer) {
        return -1;
    }

    int transferred = 0;
    // Relaxed 5ms timeout for better compatibility
    const int res = libusb_bulk_transfer(m_handle,
                                         m_inEndpoint,
                                         buffer,
                                         static_cast<int>(maxSize),
                                         &transferred,
                                         OPTIFI_USB_READ_TIMEOUT_MS);
    if (res == LIBUSB_SUCCESS) {
        return transferred;
    }
    if (res == LIBUSB_ERROR_TIMEOUT) {
        return transferred > 0 ? transferred : 0;
    }

    // Only log serious errors, ignore timeouts
    OPTIFI_LOG_ERR(OPTIFI_TAG_USB, "READ ERROR: %s", libusb_error_name(res));
    if (res == LIBUSB_ERROR_NO_DEVICE || res == LIBUSB_ERROR_IO) {
        disconnect();
    }
    return -1;
}

bool USB_HARDWARE::isConnected() const {
    return m_handle != nullptr;
}

void USB_HARDWARE::disconnect() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_handle) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_USB,
                        "Releasing interface %u and closing device...",
                        OPTIFI_USB_INTERFACE_IDX);
        libusb_release_interface(m_handle, OPTIFI_USB_INTERFACE_IDX);
        libusb_close(m_handle);
        m_handle = nullptr;
    }
    if (m_ctx) {
        libusb_exit(m_ctx);
        m_ctx = nullptr;
    }
}
