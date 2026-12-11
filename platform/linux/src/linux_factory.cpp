/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "platform/platform_factory.h"
#include "config/engine_constants.h"
#include "hardware/usb_hardware.h"
#include "linux_adapter.h"
#include "linux_ipc_server.h"

std::unique_ptr<I_ADAPTER> create_adapter(const char* name) {
    return std::make_unique<LINUX_ADAPTER>(name);
}

std::unique_ptr<I_IPC_SERVER> create_ipc_server(const char* path) {
    return std::make_unique<LINUX_IPC_SERVER>(path);
}

std::unique_ptr<I_HARDWARE> create_hardware() {
    return std::make_unique<USB_HARDWARE>(
        OPTIFI_USB_VID,
        OPTIFI_USB_PID,
        OPTIFI_USB_EP_OUT,
        OPTIFI_USB_EP_IN);
}
