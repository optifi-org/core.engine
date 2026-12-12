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
    if (m_handle.load() && m_linkHealthy.load()) {
        return true;
    }
    if (m_handle.load()) {
        libusb_device_handle* oldHandle = m_handle.exchange(nullptr);
        if (oldHandle) {
            libusb_release_interface(oldHandle, OPTIFI_USB_INTERFACE_IDX);
            libusb_close(oldHandle);
        }
    }

    if (!m_ctx) {
        const int res = libusb_init(&m_ctx);
        if (res < 0) {
            return false;
        }
    }

    libusb_device** devList = nullptr;
    const ssize_t devCount = libusb_get_device_list(m_ctx, &devList);
    libusb_device_handle* opened = nullptr;
    bool targetPresent = false;
    bool sawBootloaderUsbJtag = false;
    bool sawUartBridge = false;
    int lastOpenErr = LIBUSB_ERROR_NOT_FOUND;

    if (devCount > 0 && devList) {
        for (ssize_t i = 0; i < devCount; i++) {
            libusb_device_descriptor desc{};
            if (libusb_get_device_descriptor(devList[i], &desc) != LIBUSB_SUCCESS) {
                continue;
            }
            if (desc.idVendor == m_vid && desc.idProduct == m_pid) {
                targetPresent = true;
                const int openRes = libusb_open(devList[i], &opened);
                if (openRes == LIBUSB_SUCCESS && opened) {
                    break;
                }
                lastOpenErr = openRes;
                opened = nullptr;
            } else if (desc.idVendor == 0x303AU && desc.idProduct == 0x1001U) {
                sawBootloaderUsbJtag = true;
            } else if (desc.idVendor == 0x10C4U && desc.idProduct == 0xEA60U) {
                sawUartBridge = true;
            }
        }
        libusb_free_device_list(devList, 1);
    }

    if (!opened) {
        if (targetPresent) {
            OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                           "CRITICAL: Found OptiFi %04x:%04x on USB bus, but open failed: %s (check WinUSB driver binding or permissions).",
                           m_vid,
                           m_pid,
                           libusb_error_name(lastOpenErr));
        } else if (sawBootloaderUsbJtag) {
            OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                           "CRITICAL: Device %04x:%04x NOT FOUND; detected ESP32-S3 USB-JTAG/Bootloader (303a:1001). Flash OptiFi firmware first.",
                           m_vid,
                           m_pid);
        } else if (sawUartBridge) {
            OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                           "CRITICAL: Device %04x:%04x NOT FOUND; detected CP210x UART only (10c4:ea60). Connect the Native USB (OTG) port as well.",
                           m_vid,
                           m_pid);
        } else {
            OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                           "CRITICAL: Device %04x:%04x NOT FOUND on USB bus. (Check if ESP32 is powered and Native USB cable is connected)",
                           m_vid,
                           m_pid);
        }
        return false;
    }

    PLATFORM_UTILS::configureUsbDevice(opened);

    OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Claiming interface %u (Vendor Data)...", OPTIFI_USB_INTERFACE_IDX);
    const int res = libusb_claim_interface(opened, OPTIFI_USB_INTERFACE_IDX);
    if (res < 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_USB,
                       "CRITICAL: Failed to claim interface %u: %s",
                       OPTIFI_USB_INTERFACE_IDX,
                       libusb_error_name(res));
        libusb_close(opened);
        return false;
    }

    m_handle.store(opened);
    m_linkHealthy.store(true);
    OPTIFI_LOG_INFO(OPTIFI_TAG_USB,
                    "SUCCESS: Connected to Hardware. OUT=0x%02x IN=0x%02x",
                    m_outEndpoint,
                    m_inEndpoint);
    return true;
}

void USB_HARDWARE::sendPacket(const uint8_t* data, uint32_t size) {
    libusb_device_handle* handle = m_handle.load();
    if (!handle || !m_linkHealthy.load() || !data || size == 0) {
        return;
    }

    int transferred = 0;
    const int res = libusb_bulk_transfer(handle,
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
                m_linkHealthy.store(false);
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
    libusb_device_handle* handle = m_handle.load();
    if (!handle || !m_linkHealthy.load() || !buffer) {
        return -1;
    }

    int transferred = 0;
    const int res = libusb_bulk_transfer(handle,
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

    OPTIFI_LOG_ERR(OPTIFI_TAG_USB, "READ ERROR: %s", libusb_error_name(res));
    if (res == LIBUSB_ERROR_NO_DEVICE || res == LIBUSB_ERROR_IO) {
        m_linkHealthy.store(false);
    }
    return -1;
}

bool USB_HARDWARE::isConnected() const {
    return m_handle.load() != nullptr && m_linkHealthy.load();
}

void USB_HARDWARE::disconnect() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_linkHealthy.store(false);
    libusb_device_handle* handle = m_handle.exchange(nullptr);
    if (handle) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_USB,
                        "Releasing interface %u and closing device...",
                        OPTIFI_USB_INTERFACE_IDX);
        libusb_release_interface(handle, OPTIFI_USB_INTERFACE_IDX);
        libusb_close(handle);
    }
    if (m_ctx) {
        libusb_exit(m_ctx);
        m_ctx = nullptr;
    }
}
