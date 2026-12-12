/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "linux_ipc_server.h"
#include "config/engine_constants.h"
#include "ipc/ipc_protocol.h"

#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static constexpr int IPC_LISTEN_BACKLOG = 1;
static constexpr mode_t IPC_SOCKET_MODE = 0666;

LINUX_IPC_SERVER::LINUX_IPC_SERVER(const char* path) {
    if (path) {
        std::strncpy(m_path, path, sizeof(m_path) - 1);
        m_path[sizeof(m_path) - 1] = '\0';
    }
}

LINUX_IPC_SERVER::~LINUX_IPC_SERVER() {
    stopListening();
}

bool LINUX_IPC_SERVER::startListening() {
    m_running.store(true);
    m_thread = std::thread(&LINUX_IPC_SERVER::serverLoop, this);
    return true;
}

void LINUX_IPC_SERVER::stopListening() {
    m_running.store(false);
    if (m_serverFd >= 0) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Stopping server.");
        shutdown(m_serverFd, SHUT_RDWR);
        close(m_serverFd);
        m_serverFd = -1;
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    if (m_path[0] != '\0') {
        unlink(m_path);
    }
}

DRIVER_PRESET LINUX_IPC_SERVER::getCurrentPreset() const {
    return m_mailbox.getCurrentPreset();
}

bool LINUX_IPC_SERVER::hasPendingScan() {
    return m_mailbox.hasPendingScan();
}

void LINUX_IPC_SERVER::clearPendingScan() {
    m_mailbox.clearPendingScan();
}

bool LINUX_IPC_SERVER::popPendingWifiConnect(char* outSsid, size_t ssidCap, char* outPass, size_t passCap) {
    return m_mailbox.popPendingWifiConnect(outSsid, ssidCap, outPass, passCap);
}

bool LINUX_IPC_SERVER::popPendingForgetWifi() {
    return m_mailbox.popPendingForgetWifi();
}

bool LINUX_IPC_SERVER::popPendingTraceMode(bool* outEnabled) {
    return m_mailbox.popPendingTraceMode(outEnabled);
}

bool LINUX_IPC_SERVER::popPendingShutdownBridge() {
    return m_mailbox.popPendingShutdownBridge();
}

bool LINUX_IPC_SERVER::broadcastTelemetry(uint64_t cpuCostUs, size_t packetSizeBytes, uint64_t packetCount) {
    const int cli = m_clientFd.load();
    if (cli < 0) {
        return false;
    }

    char outBuf[OPTIFI_IPC_MSG_BUF_SIZE];
    const int len = IPC_CODEC::formatTelemetry(outBuf, sizeof(outBuf), cpuCostUs, packetSizeBytes, packetCount);
    if (len <= 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_writeMutex);
    return send(cli, outBuf, static_cast<size_t>(len), MSG_DONTWAIT | MSG_NOSIGNAL) > 0;
}

bool LINUX_IPC_SERVER::broadcastMessage(const char* msg) {
    const int cli = m_clientFd.load();
    if (cli < 0 || !msg) {
        return false;
    }

    char outBuf[OPTIFI_IPC_MSG_BUF_SIZE];
    const int len = IPC_CODEC::formatMessage(outBuf, sizeof(outBuf), msg);
    if (len <= 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_writeMutex);
    return send(cli, outBuf, static_cast<size_t>(len), MSG_DONTWAIT | MSG_NOSIGNAL) > 0;
}

void LINUX_IPC_SERVER::serverLoop() {
    m_serverFd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (m_serverFd < 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_IPC, "FAILED to create socket %s", m_path);
        return;
    }

    unlink(m_path);

    struct sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", m_path);

    if (bind(m_serverFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_IPC, "FAILED to bind socket %s", m_path);
        close(m_serverFd);
        m_serverFd = -1;
        return;
    }

    chmod(m_path, IPC_SOCKET_MODE);
    listen(m_serverFd, IPC_LISTEN_BACKLOG);
    OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Listener thread started.");

    while (m_running.load()) {
        struct pollfd pfd = {m_serverFd, POLLIN, 0};
        if (poll(&pfd, 1, OPTIFI_IPC_POLL_TIMEOUT_MS) > 0) {
            const int cli = accept(m_serverFd, nullptr, nullptr);
            if (cli >= 0) {
                OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Frontend CONNECTED.");
                m_clientFd.store(cli);
                handleClient(cli);
                OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Frontend DISCONNECTED.");
                close(cli);
                m_clientFd.store(-1);
            }
        }
    }
}

void LINUX_IPC_SERVER::handleClient(int clientFd) {
    char buf[OPTIFI_IPC_CMD_BUF_SIZE];

    while (m_running.load()) {
        struct pollfd cpfd = {clientFd, POLLIN, 0};
        if (poll(&cpfd, 1, OPTIFI_IPC_CLIENT_POLL_MS) > 0) {
            const ssize_t n = read(clientFd, buf, sizeof(buf) - 1);
            if (n <= 0) {
                break;
            }
            buf[n] = '\0';
            m_mailbox.processBuffer(buf, static_cast<size_t>(n));
        }
    }
}
