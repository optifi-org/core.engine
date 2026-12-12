/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>

enum class DRIVER_PRESET : uint8_t {
    PERFORMANCE = 0,
    BATTERY = 1,
    BALANCED = 2
};

class I_IPC_SERVER {
public:
    virtual ~I_IPC_SERVER() = default;
    virtual bool startListening() = 0;
    virtual void stopListening() = 0;
    virtual DRIVER_PRESET getCurrentPreset() const = 0;
    virtual bool hasPendingScan() = 0;
    virtual void clearPendingScan() = 0;
    virtual bool popPendingWifiConnect(char* outSsid, size_t ssidCap, char* outPass, size_t passCap) {
        (void)outSsid;
        (void)ssidCap;
        (void)outPass;
        (void)passCap;
        return false;
    }
    virtual bool popPendingForgetWifi() { return false; }
    virtual bool popPendingTraceMode(bool* outEnabled) {
        (void)outEnabled;
        return false;
    }
    virtual bool popPendingShutdownBridge() { return false; }
    virtual bool broadcastTelemetry(uint64_t cpuCostUs, size_t packetSizeBytes, uint64_t packetCount = 1) = 0;
    virtual bool broadcastMessage(const char* msg) = 0;
};
