/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include "config/optifi_macros.h"
#include "ipc/i_ipc_server.h"
#include "ipc/ipc_protocol.h"

class LINUX_IPC_SERVER : public I_IPC_SERVER {
public:
    explicit LINUX_IPC_SERVER(const char* path);
    ~LINUX_IPC_SERVER() override;

    OPTIFI_NON_COPYABLE(LINUX_IPC_SERVER);

    bool startListening() override;
    void stopListening() override;
    DRIVER_PRESET getCurrentPreset() const override;
    bool hasPendingScan() override;
    void clearPendingScan() override;
    bool popPendingWifiConnect(char* outSsid, size_t ssidCap, char* outPass, size_t passCap) override;
    bool popPendingForgetWifi() override;
    bool popPendingTraceMode(bool* outEnabled) override;
    bool popPendingShutdownBridge() override;
    bool broadcastTelemetry(uint64_t cpuCostUs, size_t packetSizeBytes, uint64_t packetCount = 1) override;
    bool broadcastMessage(const char* msg) override;

private:
    void serverLoop();
    void handleClient(int clientFd);

    char m_path[108]{};
    int m_serverFd = -1;
    std::atomic<int> m_clientFd{-1};
    std::atomic<bool> m_running{false};
    std::thread m_thread;
    std::mutex m_writeMutex;
    IPC_COMMAND_MAILBOX m_mailbox;
};
