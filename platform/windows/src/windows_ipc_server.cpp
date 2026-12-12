/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "windows_ipc_server.h"
#include "config/engine_constants.h"
#include "ipc/ipc_protocol.h"
#include <cstring>

WINDOWS_IPC_SERVER::WINDOWS_IPC_SERVER(const char* path) {
    if (path) {
        std::strncpy(m_path, path, sizeof(m_path) - 1);
        m_path[sizeof(m_path) - 1] = '\0';
    }
}

WINDOWS_IPC_SERVER::~WINDOWS_IPC_SERVER() {
    stopListening();
}

bool WINDOWS_IPC_SERVER::startListening() {
    m_running.store(true);
    m_thread = std::thread(&WINDOWS_IPC_SERVER::serverLoop, this);
    return true;
}

void WINDOWS_IPC_SERVER::stopListening() {
    m_running.store(false);
    if (m_pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(m_pipe);
        m_pipe = INVALID_HANDLE_VALUE;
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

DRIVER_PRESET WINDOWS_IPC_SERVER::getCurrentPreset() const {
    return m_mailbox.getCurrentPreset();
}

bool WINDOWS_IPC_SERVER::hasPendingScan() {
    return m_mailbox.hasPendingScan();
}

void WINDOWS_IPC_SERVER::clearPendingScan() {
    m_mailbox.clearPendingScan();
}

bool WINDOWS_IPC_SERVER::popPendingWifiConnect(char* outSsid, size_t ssidCap, char* outPass, size_t passCap) {
    return m_mailbox.popPendingWifiConnect(outSsid, ssidCap, outPass, passCap);
}

bool WINDOWS_IPC_SERVER::popPendingForgetWifi() {
    return m_mailbox.popPendingForgetWifi();
}

bool WINDOWS_IPC_SERVER::popPendingTraceMode(bool* outEnabled) {
    return m_mailbox.popPendingTraceMode(outEnabled);
}

bool WINDOWS_IPC_SERVER::popPendingShutdownBridge() {
    return m_mailbox.popPendingShutdownBridge();
}

bool WINDOWS_IPC_SERVER::broadcastTelemetry(uint64_t cpuCostUs, size_t packetSizeBytes, uint64_t packetCount) {
    if (m_pipe == INVALID_HANDLE_VALUE) {
        return false;
    }

    char outBuf[OPTIFI_IPC_MSG_BUF_SIZE];
    const int len = IPC_CODEC::formatTelemetry(outBuf, sizeof(outBuf), cpuCostUs, packetSizeBytes, packetCount);
    if (len <= 0) {
        return false;
    }

    DWORD written = 0;
    std::lock_guard<std::mutex> lock(m_writeMutex);
    return WriteFile(m_pipe, outBuf, static_cast<DWORD>(len), &written, nullptr) != FALSE;
}

bool WINDOWS_IPC_SERVER::broadcastMessage(const char* msg) {
    if (m_pipe == INVALID_HANDLE_VALUE || !msg) {
        return false;
    }

    char outBuf[OPTIFI_IPC_MSG_BUF_SIZE];
    const int len = IPC_CODEC::formatMessage(outBuf, sizeof(outBuf), msg);
    if (len <= 0) {
        return false;
    }

    DWORD written = 0;
    std::lock_guard<std::mutex> lock(m_writeMutex);
    return WriteFile(m_pipe, outBuf, static_cast<DWORD>(len), &written, nullptr) != FALSE;
}

void WINDOWS_IPC_SERVER::serverLoop() {
    while (m_running.load()) {
        m_pipe = CreateNamedPipeA(
            m_path,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            1,
            OPTIFI_WIN_PIPE_BUF_SIZE,
            OPTIFI_WIN_PIPE_BUF_SIZE,
            0,
            nullptr);

        if (m_pipe == INVALID_HANDLE_VALUE) {
            Sleep(OPTIFI_WIN_PIPE_IDLE_SLEEP_MS);
            continue;
        }

        if (ConnectNamedPipe(m_pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Frontend CONNECTED.");
            handleClient();
            OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Frontend DISCONNECTED.");
        }

        CloseHandle(m_pipe);
        m_pipe = INVALID_HANDLE_VALUE;
    }
}

void WINDOWS_IPC_SERVER::handleClient() {
    char buf[OPTIFI_IPC_CMD_BUF_SIZE];

    while (m_running.load()) {
        DWORD available = 0;
        if (!PeekNamedPipe(m_pipe, nullptr, 0, nullptr, &available, nullptr)) {
            break;
        }

        if (available == 0) {
            Sleep(OPTIFI_WIN_PIPE_IDLE_SLEEP_MS);
            continue;
        }

        DWORD bytesRead = 0;
        if (ReadFile(m_pipe, buf, sizeof(buf) - 1, &bytesRead, nullptr) && bytesRead > 0) {
            buf[bytesRead] = '\0';
            m_mailbox.processBuffer(buf, static_cast<size_t>(bytesRead));
        } else {
            break;
        }
    }
}
