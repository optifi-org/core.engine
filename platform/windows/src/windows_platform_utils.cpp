/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "platform/platform_utils.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include <windows.h>

static SHUTDOWN_CALLBACK_FN G_WIN_SHUTDOWN_CALLBACK = nullptr;

static BOOL WINAPI windows_console_handler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT ||
        ctrlType == CTRL_BREAK_EVENT ||
        ctrlType == CTRL_CLOSE_EVENT) {
        if (G_WIN_SHUTDOWN_CALLBACK) {
            G_WIN_SHUTDOWN_CALLBACK();
        }
        return TRUE;
    }
    return FALSE;
}

void PLATFORM_UTILS::setupSignalHandler(SHUTDOWN_CALLBACK_FN onShutdown) {
    G_WIN_SHUTDOWN_CALLBACK = onShutdown;
    SetConsoleCtrlHandler(windows_console_handler, TRUE);
}

PLATFORM_CONFIG PLATFORM_UTILS::getDefaultConfig() {
    return {
        OPTIFI_WIN_IPC_PATH,
        OPTIFI_WIN_ADAPTER_NAME,
        OPTIFI_STATIC_IP,
        OPTIFI_GATEWAY_IP,
        OPTIFI_SUBNET_MASK
    };
}

void PLATFORM_UTILS::configureUsbDevice(struct libusb_device_handle* handle) {
    OPTIFI_UNUSED(handle);
    OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Device opened. Skipping reset/auto-detach on Windows.");
}
