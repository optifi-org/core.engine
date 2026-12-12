/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "wintun_api.h"
#include "config/engine_constants.h"
#include <cstdint>

#define OPTIFI_LOAD_WINTUN_PROC(lib, member, type, symbolName)                                  \
    do {                                                                                        \
        (member) = reinterpret_cast<type*>(                                                     \
            reinterpret_cast<std::uintptr_t>(GetProcAddress((lib), (symbolName))));             \
        if (!(member)) {                                                       \
            OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER,                                 \
                           "CRITICAL: Missing Wintun export: %s",              \
                           (symbolName));                                      \
            unload();                                                          \
            return false;                                                      \
        }                                                                      \
    } while (0)

WINTUN_API::~WINTUN_API() {
    unload();
}

bool WINTUN_API::load() {
    if (m_lib) {
        return true;
    }

    m_lib = LoadLibraryA(OPTIFI_WINTUN_DLL_NAME);
    if (!m_lib) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER,
                       "CRITICAL: Could not find or load %s! Error: %lu",
                       OPTIFI_WINTUN_DLL_NAME,
                       static_cast<unsigned long>(GetLastError()));
        OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER,
                       "Ensure wintun.dll is in the same folder as the executable.");
        return false;
    }

    OPTIFI_LOAD_WINTUN_PROC(m_lib, createAdapter, WINTUN_CREATE_ADAPTER_FUNC, "WintunCreateAdapter");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, closeAdapter, WINTUN_CLOSE_ADAPTER_FUNC, "WintunCloseAdapter");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, startSession, WINTUN_START_SESSION_FUNC, "WintunStartSession");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, endSession, WINTUN_END_SESSION_FUNC, "WintunEndSession");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, getReadWaitEvent, WINTUN_GET_READ_WAIT_EVENT_FUNC, "WintunGetReadWaitEvent");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, receivePacket, WINTUN_RECEIVE_PACKET_FUNC, "WintunReceivePacket");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, releaseReceivePacket, WINTUN_RELEASE_RECEIVE_PACKET_FUNC, "WintunReleaseReceivePacket");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, allocateSendPacket, WINTUN_ALLOCATE_SEND_PACKET_FUNC, "WintunAllocateSendPacket");
    OPTIFI_LOAD_WINTUN_PROC(m_lib, sendPacket, WINTUN_SEND_PACKET_FUNC, "WintunSendPacket");

    return true;
}

void WINTUN_API::unload() {
    createAdapter = nullptr;
    closeAdapter = nullptr;
    startSession = nullptr;
    endSession = nullptr;
    getReadWaitEvent = nullptr;
    receivePacket = nullptr;
    releaseReceivePacket = nullptr;
    allocateSendPacket = nullptr;
    sendPacket = nullptr;

    if (m_lib) {
        FreeLibrary(m_lib);
        m_lib = nullptr;
    }
}

bool WINTUN_API::isLoaded() const {
    return m_lib != nullptr;
}
