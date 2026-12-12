/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include "engine/bridge_engine.h"
#include "platform/platform_factory.h"
#include "platform/platform_utils.h"

static BRIDGE_ENGINE* G_ENGINE_INSTANCE = nullptr;

static void handle_shutdown_signal() {
    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Shutdown signal received.");
    if (G_ENGINE_INSTANCE) {
        G_ENGINE_INSTANCE->stop();
    }
}

static const char* resolve_oflog_path(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; i++) {
        if (std::strcmp(argv[i], "--oflog") == 0 && argv[i + 1][0] != '\0') {
            return argv[i + 1];
        }
    }
    const char* envPath = std::getenv(OPTIFI_OFLOG_PATH_ENV);
    if (envPath && envPath[0] != '\0') {
        return envPath;
    }
#ifdef _WIN32
    return OPTIFI_WIN_OFLOG_PATH;
#else
    return OPTIFI_LINUX_OFLOG_PATH;
#endif
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "--- OptiFi Unified Core Engine [%s] ---", OPTIFI_BUILD_SERIES);

    const PLATFORM_CONFIG config = PLATFORM_UTILS::getDefaultConfig();
    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE,
                    "Config: IPC=%s Adapter=%s IP=%s",
                    config.ipcPath,
                    config.adapterName,
                    config.staticIp);

    auto ipcServer = create_ipc_server(config.ipcPath);
    auto hardware = create_hardware();
    auto adapter = create_adapter(config.adapterName);

    BRIDGE_ENGINE engine(std::move(adapter),
                         std::move(hardware),
                         std::move(ipcServer),
                         config.ipcPath);
    engine.setOflogPath(resolve_oflog_path(argc, argv));

    G_ENGINE_INSTANCE = &engine;
    PLATFORM_UTILS::setupSignalHandler(&handle_shutdown_signal);

    if (!engine.initialize()) {
        G_ENGINE_INSTANCE = nullptr;
        return 1;
    }

    engine.run();
    G_ENGINE_INSTANCE = nullptr;
    return 0;
}
