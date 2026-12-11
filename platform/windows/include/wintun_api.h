/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <winsock2.h>
#include <windows.h>
#include "wintun.h"
#include "config/optifi_macros.h"

class WINTUN_API {
public:
    WINTUN_API() = default;
    ~WINTUN_API();

    OPTIFI_NON_COPYABLE(WINTUN_API);

    bool load();
    void unload();
    bool isLoaded() const;

    WINTUN_CREATE_ADAPTER_FUNC* createAdapter = nullptr;
    WINTUN_CLOSE_ADAPTER_FUNC* closeAdapter = nullptr;
    WINTUN_START_SESSION_FUNC* startSession = nullptr;
    WINTUN_END_SESSION_FUNC* endSession = nullptr;
    WINTUN_GET_READ_WAIT_EVENT_FUNC* getReadWaitEvent = nullptr;
    WINTUN_RECEIVE_PACKET_FUNC* receivePacket = nullptr;
    WINTUN_RELEASE_RECEIVE_PACKET_FUNC* releaseReceivePacket = nullptr;
    WINTUN_ALLOCATE_SEND_PACKET_FUNC* allocateSendPacket = nullptr;
    WINTUN_SEND_PACKET_FUNC* sendPacket = nullptr;

private:
    HMODULE m_lib = nullptr;
};
