/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <memory>
#include <mutex>
#include <thread>

#include "adapter/i_adapter.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include "hardware/i_hardware.h"
#include "ipc/i_ipc_server.h"
#include "network/packet_processor.h"
#include "protocol/opti_protocol.h"
#include "telemetry/oflog_writer.h"
#include "telemetry/profiler.h"

enum class ENGINE_STAGE : int {
    STARTUP = 0,
    LOOP_TOP = 1,
    ADAPTER_READ = 2,
    USB_SEND = 3,
    USB_READ = 4,
    IPC_WRITE = 5,
    SLEEP = 6
};

struct BRIDGE_STATS {
    uint64_t txPackets = 0;
    uint64_t rxPackets = 0;
    uint64_t txBytes = 0;
    uint64_t rxBytes = 0;
    uint64_t arpPackets = 0;
    uint64_t icmpPackets = 0;
    uint64_t tcpPackets = 0;
    uint64_t udpPackets = 0;
    uint64_t dnsPackets = 0;
    uint64_t ipv6Packets = 0;
    uint64_t otherPackets = 0;
    uint64_t droppedPackets = 0;
};

class BRIDGE_ENGINE {
public:
    BRIDGE_ENGINE(std::unique_ptr<I_ADAPTER> adapter,
                  std::unique_ptr<I_HARDWARE> hardware,
                  std::unique_ptr<I_IPC_SERVER> ipcServer,
                  const char* ipcPath);
    ~BRIDGE_ENGINE();

    OPTIFI_NON_COPYABLE(BRIDGE_ENGINE);

    void setOflogPath(const char* path);
    bool initialize();
    void run();
    void stop();
    void stepOnce();
    bool isShutdownRequested() const { return m_shutdownRequested.load(); }

    const BRIDGE_STATS& getStats() const;

private:
    void startControl();
    void stopControl();
    void controlLoop();
    void startUsbRx();
    void stopUsbRx();
    void usbRxLoop();

    void runControlTick(std::time_t now);
    void snapshotStats();
    void flushHotTelemetry();
    void publishPeriodicStats(std::time_t now);
    void checkHardwareReconnect(std::time_t now);
    void syncTraceMode();
    void syncBridgeShutdown();
    void syncPowerPreset();
    void syncScanRequest();
    void syncWifiConfig();
    void recordPacketMetrics(uint8_t directionByte,
                             const char* direction,
                             const PACKET_SUMMARY& summary,
                             uint32_t bytes,
                             uint64_t costUs);
    bool pumpAdapterToUsb(bool debugLoop);
    bool pumpUsbToAdapter(bool debugLoop);
    int getPollSleepUs(DRIVER_PRESET preset) const;

    static void onUsbFrameDecoded(const DECODED_FRAME* frame, void* userData);
    static const char* stageName(ENGINE_STAGE stage);

    std::unique_ptr<I_ADAPTER> m_adapter;
    std::unique_ptr<I_HARDWARE> m_hardware;
    std::unique_ptr<I_IPC_SERVER> m_ipcServer;
    const char* m_ipcPath;
    char m_oflogPath[512]{};

    OPTI_FRAME_CODEC m_frameCodec;
    PACKET_PROCESSOR m_packetProcessor;
    PROFILER m_profiler;
    OFLOG_WRITER m_oflog;

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_controlRunning{false};
    std::atomic<bool> m_usbRxRunning{false};
    std::atomic<bool> m_shutdownRequested{false};
    std::atomic<bool> m_diagTraceEnabled{OPTIFI_DEFAULT_DIAG_TRACE != 0};
    std::atomic<ENGINE_STAGE> m_debugStage{ENGINE_STAGE::STARTUP};
    std::thread m_controlThread;
    std::thread m_usbRxThread;
    mutable std::mutex m_statsMutex;
    std::mutex m_diagMutex;

    // Hot Data-Plane lock-free accumulators (zero mutex / IPC contention per packet)
    std::atomic<uint64_t> m_hotTxPackets{0};
    std::atomic<uint64_t> m_hotRxPackets{0};
    std::atomic<uint64_t> m_hotTxBytes{0};
    std::atomic<uint64_t> m_hotRxBytes{0};
    std::atomic<uint64_t> m_hotDroppedPackets{0};
    std::atomic<uint64_t> m_hotProtoCounts[8]{};
    std::atomic<uint64_t> m_winPackets{0};
    std::atomic<uint64_t> m_winBytes{0};
    std::atomic<uint64_t> m_winLatencyUs{0};

    uint8_t m_hwReadBuf[OPTIFI_IO_BUFFER_SIZE]{};
    uint8_t m_usbTxBuf[OPTIFI_IO_BUFFER_SIZE]{};
    char m_lastWifiStatus[OPTIFI_IPC_MSG_BUF_SIZE]{};
    bool m_lastHwConnected = false;
    bool m_forcePresetSync = false;

    DRIVER_PRESET m_lastPreset = DRIVER_PRESET::BALANCED;
    std::time_t m_lastHwRetry = 0;
    std::time_t m_lastLogTime = 0;
    std::chrono::steady_clock::time_point m_lastPktEventTime{};
    int m_debugLoopCount = 0;

    BRIDGE_STATS m_stats{};
};
