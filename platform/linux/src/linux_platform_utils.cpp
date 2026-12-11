/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "platform/platform_utils.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"

#include <csignal>
#include <libusb-1.0/libusb.h>

static SHUTDOWN_CALLBACK_FN G_LINUX_SHUTDOWN_CALLBACK = nullptr;

static void linux_signal_handler(int sig) {
    OPTIFI_LOG_INFO(OPTIFI_TAG_PAL, "Signal %d received.", sig);
    if (G_LINUX_SHUTDOWN_CALLBACK) {
        G_LINUX_SHUTDOWN_CALLBACK();
    }
}

void PLATFORM_UTILS::setupSignalHandler(SHUTDOWN_CALLBACK_FN onShutdown) {
    G_LINUX_SHUTDOWN_CALLBACK = onShutdown;
    std::signal(SIGINT, linux_signal_handler);
    std::signal(SIGTERM, linux_signal_handler);
    std::signal(SIGHUP, linux_signal_handler);
    std::signal(SIGQUIT, linux_signal_handler);
    std::signal(SIGPIPE, SIG_IGN);
}

PLATFORM_CONFIG PLATFORM_UTILS::getDefaultConfig() {
    return {
        OPTIFI_LINUX_IPC_PATH,
        OPTIFI_LINUX_ADAPTER_NAME,
        OPTIFI_STATIC_IP,
        OPTIFI_GATEWAY_IP,
        OPTIFI_SUBNET_MASK
    };
}

void PLATFORM_UTILS::configureUsbDevice(struct libusb_device_handle* handle) {
    OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Device opened. Resetting...");
    libusb_reset_device(handle);
    OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Setting auto-detach-kernel-driver...");
    libusb_set_auto_detach_kernel_driver(handle, 1);
}
