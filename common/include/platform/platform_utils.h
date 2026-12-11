/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

struct libusb_device_handle;

using SHUTDOWN_CALLBACK_FN = void (*)(void);

struct PLATFORM_CONFIG {
    const char* ipcPath;
    const char* adapterName;
    const char* staticIp;
    const char* gatewayIp;
    const char* subnetMask;
};

class PLATFORM_UTILS {
public:
    // Sets up Ctrl+C / SIGINT handlers in a way the OS understands
    static void setupSignalHandler(SHUTDOWN_CALLBACK_FN onShutdown);

    // Returns configuration specific to the running OS
    static PLATFORM_CONFIG getDefaultConfig();

    // Configures USB device hooks for the running OS
    static void configureUsbDevice(struct libusb_device_handle* handle);
};
