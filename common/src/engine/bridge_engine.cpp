/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "engine/bridge_engine.h"
#include "ipc/ipc_protocol.h"
#include <chrono>
#include <cstdio>
#include <cstring>

BRIDGE_ENGINE::BRIDGE_ENGINE(std::unique_ptr<I_ADAPTER> adapter,
                             std::unique_ptr<I_HARDWARE> hardware,
                             std::unique_ptr<I_IPC_SERVER> ipcServer,
                             const char* ipcPath)
    : m_adapter(std::move(adapter))
    , m_hardware(std::move(hardware))
    , m_ipcServer(std::move(ipcServer))
    , m_ipcPath(ipcPath) {
}

BRIDGE_ENGINE::~BRIDGE_ENGINE() {
    stop();
    stopUsbRx();
    stopControl();
    m_oflog.close();

    if (m_adapter) {
        m_adapter->shutdown();
    }
    if (m_hardware) {
        m_hardware->disconnect();
    }
    if (m_ipcServer) {
        m_ipcServer->stopListening();
    }
}

void BRIDGE_ENGINE::setOflogPath(const char* path) {
    if (path) {
        std::snprintf(m_oflogPath, sizeof(m_oflogPath), "%s", path);
    } else {
        m_oflogPath[0] = '\0';
    }
}

bool BRIDGE_ENGINE::initialize() {
    if (!m_ipcServer || !m_hardware || !m_adapter) {
        return false;
    }

    if (m_oflogPath[0] != '\0') {
        if (m_oflog.open(m_oflogPath)) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Binary .oflog active -> %s", m_oflogPath);
            m_oflog.writeHostLog(
                OPTIFI_LOG_LVL_INFO, OPTIFI_LOG_TAG_CORE, OPTIFI_EVT_HOST_ENGINE_START, 0, 0, 0);
        } else {
            OPTIFI_LOG_ERR(OPTIFI_TAG_CORE, "Failed to open .oflog at %s", m_oflogPath);
        }
    }

    if (m_ipcServer->startListening()) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Server listening on %s", m_ipcPath ? m_ipcPath : "");
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Initializing hardware...");
    if (!m_hardware->initialize()) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_CORE, "Hardware initialization failed!");
    }
    m_lastHwConnected = m_hardware->isConnected();
    if (m_lastHwConnected) {
        m_oflog.writeHostLog(
            OPTIFI_LOG_LVL_INFO, OPTIFI_LOG_TAG_USB, OPTIFI_EVT_HOST_USB_CONNECTED, 1, 0, 0);
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Initializing network adapter...");
    if (!m_adapter->initialize() || !m_adapter->startSession(OPTIFI_SESSION_BUFFER_SIZE)) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_CORE, "CRITICAL: Failed to initialize adapter! (Try running with sudo)");
        return false;
    }

    m_lastPreset = m_ipcServer->getCurrentPreset();
    m_lastLogTime = std::time(nullptr);
    m_lastHwRetry = 0;

    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "--- Core Engine Online (Hot/Control Planes Segregated) ---");
    return true;
}

void BRIDGE_ENGINE::run() {
    m_running.store(true);
    startControl();
    if (m_hardware && m_hardware->isConnected()) {
        startUsbRx();
    }

    while (m_running.load()) {
        stepOnce();
    }

    stopUsbRx();
    stopControl();
    snapshotStats();
    m_oflog.writeHostLog(
        OPTIFI_LOG_LVL_INFO, OPTIFI_LOG_TAG_CORE, OPTIFI_EVT_HOST_ENGINE_STOP, 0, 0, 0);
    m_oflog.flush();
}

void BRIDGE_ENGINE::stop() {
    m_running.store(false);
    m_usbRxRunning.store(false);
    m_controlRunning.store(false);
}

void BRIDGE_ENGINE::stepOnce() {
    m_debugStage.store(ENGINE_STAGE::LOOP_TOP, std::memory_order_relaxed);
    const bool debugLoop = (m_debugLoopCount < OPTIFI_DEBUG_LOOP_LOG_LIMIT);

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "tick %d", m_debugLoopCount);
    }

    const DRIVER_PRESET currentPreset = m_ipcServer->getCurrentPreset();
    const int sleepUs = getPollSleepUs(currentPreset);

    const bool hasOsPacket = pumpAdapterToUsb(debugLoop);
    bool hasUsbPacket = false;
    // Inline USB RX only when called standalone in unit tests (or before dedicated RX thread runs).
    if (!m_usbRxRunning.load(std::memory_order_relaxed)) {
        hasUsbPacket = pumpUsbToAdapter(debugLoop);
    }

    // Inline control & telemetry sync only in single-step unit test mode (when m_controlThread is inactive).
    if (!m_controlRunning.load(std::memory_order_relaxed)) {
        runControlTick(std::time(nullptr));
    }

    if (!hasOsPacket && !hasUsbPacket && sleepUs > 0) {
        m_debugStage.store(ENGINE_STAGE::SLEEP, std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::microseconds(sleepUs));
    }

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "done");
        m_debugLoopCount++;
    }
}

const BRIDGE_STATS& BRIDGE_ENGINE::getStats() const {
    return m_stats;
}

void BRIDGE_ENGINE::startControl() {
    if (m_controlThread.joinable()) {
        return;
    }
    m_controlRunning.store(true);
    m_controlThread = std::thread(&BRIDGE_ENGINE::controlLoop, this);
}

void BRIDGE_ENGINE::stopControl() {
    m_controlRunning.store(false);
    if (m_controlThread.joinable()) {
        m_controlThread.join();
    }
}

void BRIDGE_ENGINE::controlLoop() {
    std::time_t lastWatchdogTime = std::time(nullptr);
    while (m_running.load() && m_controlRunning.load()) {
        const std::time_t now = std::time(nullptr);
        runControlTick(now);
        if (now - lastWatchdogTime >= OPTIFI_WATCHDOG_INTERVAL_SEC) {
            OPTIFI_LOG_INFO(
                OPTIFI_TAG_WATCHDOG,
                "stage=%s",
                stageName(m_debugStage.load(std::memory_order_relaxed)));
            lastWatchdogTime = now;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(OPTIFI_CONTROL_LOOP_INTERVAL_MS));
    }
}

void BRIDGE_ENGINE::runControlTick(std::time_t now) {
    snapshotStats();
    flushHotTelemetry();
    publishPeriodicStats(now);
    checkHardwareReconnect(now);
    syncTraceMode();
    syncBridgeShutdown();
    syncPowerPreset();
    syncScanRequest();
    syncWifiConfig();
}

void BRIDGE_ENGINE::startUsbRx() {
    if (m_usbRxThread.joinable()) {
        return;
    }
    m_usbRxRunning.store(true);
    m_usbRxThread = std::thread(&BRIDGE_ENGINE::usbRxLoop, this);
}

void BRIDGE_ENGINE::stopUsbRx() {
    m_usbRxRunning.store(false);
    if (m_usbRxThread.joinable()) {
        m_usbRxThread.join();
    }
}

void BRIDGE_ENGINE::usbRxLoop() {
    while (m_running.load() && m_usbRxRunning.load()) {
        if (!m_hardware || !m_hardware->isConnected()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        pumpUsbToAdapter(false);
    }
}

void BRIDGE_ENGINE::snapshotStats() {
    std::lock_guard<std::mutex> lock(m_statsMutex);
    m_stats.txPackets = m_hotTxPackets.load(std::memory_order_relaxed);
    m_stats.rxPackets = m_hotRxPackets.load(std::memory_order_relaxed);
    m_stats.txBytes = m_hotTxBytes.load(std::memory_order_relaxed);
    m_stats.rxBytes = m_hotRxBytes.load(std::memory_order_relaxed);
    m_stats.droppedPackets = m_hotDroppedPackets.load(std::memory_order_relaxed);
    m_stats.otherPackets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::OTHER)].load(std::memory_order_relaxed)
                         + m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::IPV4)].load(std::memory_order_relaxed);
    m_stats.arpPackets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::ARP)].load(std::memory_order_relaxed);
    m_stats.icmpPackets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::ICMP)].load(std::memory_order_relaxed);
    m_stats.tcpPackets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::TCP)].load(std::memory_order_relaxed);
    m_stats.udpPackets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::UDP)].load(std::memory_order_relaxed);
    m_stats.dnsPackets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::DNS)].load(std::memory_order_relaxed);
    m_stats.ipv6Packets = m_hotProtoCounts[static_cast<size_t>(PACKET_PROTO::IPV6)].load(std::memory_order_relaxed);
}

void BRIDGE_ENGINE::flushHotTelemetry() {
    const uint64_t pkts = m_winPackets.exchange(0, std::memory_order_relaxed);
    if (pkts == 0) {
        return;
    }
    const uint64_t bytes = m_winBytes.exchange(0, std::memory_order_relaxed);
    const uint64_t latSum = m_winLatencyUs.exchange(0, std::memory_order_relaxed);
    const uint64_t avgCost = latSum / pkts;
    m_ipcServer->broadcastTelemetry(avgCost > 0 ? avgCost : 1ULL, bytes, pkts);
}

void BRIDGE_ENGINE::publishPeriodicStats(std::time_t now) {
    if (now - m_lastLogTime < OPTIFI_STATS_INTERVAL_SEC) {
        return;
    }

    BRIDGE_STATS snap{};
    {
        std::lock_guard<std::mutex> lock(m_statsMutex);
        snap = m_stats;
    }
    const bool usbUp = m_hardware->isConnected();

    OPTIFI_LOG_INFO(OPTIFI_TAG_STATS,
                    "TX: %llu packets | RX: %llu packets",
                    static_cast<unsigned long long>(snap.txPackets),
                    static_cast<unsigned long long>(snap.rxPackets));

    OFLOG_HOST_STATS_PAYLOAD binStats{};
    binStats.txPackets = snap.txPackets;
    binStats.rxPackets = snap.rxPackets;
    binStats.txBytes = snap.txBytes;
    binStats.rxBytes = snap.rxBytes;
    binStats.arpPackets = snap.arpPackets;
    binStats.icmpPackets = snap.icmpPackets;
    binStats.tcpPackets = snap.tcpPackets;
    binStats.udpPackets = snap.udpPackets;
    binStats.dnsPackets = snap.dnsPackets;
    binStats.ipv6Packets = snap.ipv6Packets;
    binStats.otherPackets = snap.otherPackets;
    binStats.droppedPackets = snap.droppedPackets;
    binStats.usbConnected = usbUp ? 1 : 0;
    m_oflog.writeHostStats(binStats);
    m_oflog.flush();

    m_debugStage.store(ENGINE_STAGE::IPC_WRITE, std::memory_order_relaxed);
    char statsMsg[OPTIFI_IPC_MSG_BUF_SIZE];
    if (IPC_CODEC::formatBridgeStats(statsMsg,
                                     sizeof(statsMsg),
                                     snap.txPackets,
                                     snap.rxPackets,
                                     OPTIFI_DEFAULT_CREDITS) > 0) {
        m_ipcServer->broadcastMessage(statsMsg);
    }
    if (IPC_CODEC::formatPacketStats(statsMsg,
                                     sizeof(statsMsg),
                                     snap.txBytes,
                                     snap.rxBytes,
                                     snap.arpPackets,
                                     snap.icmpPackets,
                                     snap.tcpPackets,
                                     snap.udpPackets,
                                     snap.dnsPackets,
                                     snap.ipv6Packets,
                                     snap.otherPackets,
                                     snap.droppedPackets,
                                     usbUp) > 0) {
        m_ipcServer->broadcastMessage(statsMsg);
    }
    if (IPC_CODEC::formatHwStatus(statsMsg, sizeof(statsMsg), usbUp) > 0) {
        m_ipcServer->broadcastMessage(statsMsg);
    }
    m_lastLogTime = now;
    if (m_adapter) {
        m_adapter->maintainSession();
    }
}

void BRIDGE_ENGINE::checkHardwareReconnect(std::time_t now) {
    const bool currentlyConnected = m_hardware->isConnected();
    if (!currentlyConnected && m_lastHwConnected) {
        m_lastHwConnected = false;
        m_oflog.writeHostLog(
            OPTIFI_LOG_LVL_WARN, OPTIFI_LOG_TAG_USB, OPTIFI_EVT_HOST_USB_DISCONNECTED, 0, 0, 0);
        stopUsbRx();
        m_hardware->disconnect();
    }

    if (!currentlyConnected && (now - m_lastHwRetry >= OPTIFI_HW_RECONNECT_INTERVAL_SEC)) {
        if (m_hardware->initialize()) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Hardware successfully RECONNECTED.");
            m_lastHwConnected = true;
            m_forcePresetSync = true;
            m_frameCodec.reset();
            m_oflog.writeHostLog(
                OPTIFI_LOG_LVL_INFO, OPTIFI_LOG_TAG_USB, OPTIFI_EVT_HOST_USB_CONNECTED, 2, 0, 0);
            if (m_running.load()) {
                startUsbRx();
            }
        }
        m_lastHwRetry = now;
    }
}

void BRIDGE_ENGINE::syncTraceMode() {
    bool traceOn = false;
    if (m_ipcServer->popPendingTraceMode(&traceOn)) {
        m_diagTraceEnabled.store(traceOn, std::memory_order_relaxed);
        OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "On-demand packet tracing -> %s", traceOn ? "ENABLED" : "DISABLED");
    }
}

void BRIDGE_ENGINE::syncBridgeShutdown() {
    if (m_ipcServer->popPendingShutdownBridge()) {
        m_shutdownRequested.store(true);
        OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Graceful bridge shutdown requested over IPC.");
        m_ipcServer->broadcastMessage("MSG|SYSTEM: Shutting down bridge and restoring host network...");
        stop();
    }
}

void BRIDGE_ENGINE::syncPowerPreset() {
    const DRIVER_PRESET currentPreset = m_ipcServer->getCurrentPreset();
    if (currentPreset == m_lastPreset && !m_forcePresetSync) {
        return;
    }

    uint8_t espModeByte = 1; // BALANCED -> WIFI_PS_MIN_MODEM
    if (currentPreset == DRIVER_PRESET::PERFORMANCE) {
        espModeByte = 0; // PERFORMANCE -> WIFI_PS_NONE
    } else if (currentPreset == DRIVER_PRESET::BATTERY) {
        espModeByte = 2; // BATTERY -> WIFI_PS_MAX_MODEM
    }

    uint8_t ctrlBuf[OPTIFI_HEADER_SIZE];
    const size_t frameSize = m_frameCodec.encodeControlFrame(
        CONTROL_OPCODE::SET_MODE,
        espModeByte,
        ctrlBuf,
        sizeof(ctrlBuf));

    if (frameSize > 0) {
        m_hardware->sendPacket(ctrlBuf, static_cast<uint32_t>(frameSize));
        OPTIFI_LOG_INFO(OPTIFI_TAG_CORE,
                        "Sent Power Mode Control Packet: %d",
                        static_cast<int>(currentPreset));
        m_oflog.writeHostLog(OPTIFI_LOG_LVL_INFO,
                             OPTIFI_LOG_TAG_CORE,
                             OPTIFI_EVT_HOST_SET_PRESET,
                             static_cast<int32_t>(currentPreset),
                             0,
                             0);
    }
    m_lastPreset = currentPreset;
    m_forcePresetSync = false;
}

void BRIDGE_ENGINE::syncScanRequest() {
    if (!m_ipcServer->hasPendingScan()) {
        return;
    }

    uint8_t ctrlBuf[OPTIFI_HEADER_SIZE];
    const size_t frameSize = m_frameCodec.encodeControlFrame(
        CONTROL_OPCODE::SCAN_WIFI,
        1,
        ctrlBuf,
        sizeof(ctrlBuf));

    if (frameSize > 0) {
        m_hardware->sendPacket(ctrlBuf, static_cast<uint32_t>(frameSize));
        OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Sent WiFi Scan Control Packet");
        m_oflog.writeHostLog(
            OPTIFI_LOG_LVL_INFO, OPTIFI_LOG_TAG_WIFI, OPTIFI_EVT_HOST_SCAN_WIFI, 0, 0, 0);
    }
    m_ipcServer->clearPendingScan();
}

void BRIDGE_ENGINE::syncWifiConfig() {
    OPTIFI_BIN_WIFI_CFG cfg{};
    if (m_ipcServer->popPendingWifiConnect(cfg.ssid, sizeof(cfg.ssid), cfg.password, sizeof(cfg.password))) {
        cfg.saveNvs = 1;
        uint8_t frameBuf[OPTIFI_HEADER_SIZE + sizeof(OPTIFI_BIN_WIFI_CFG)];
        const size_t frameSize = m_frameCodec.encodePacket(
            PACKET_TYPE::WIFI_CFG,
            reinterpret_cast<const uint8_t*>(&cfg),
            static_cast<uint16_t>(sizeof(cfg)),
            frameBuf,
            sizeof(frameBuf));
        const size_t ssidLen = std::strlen(cfg.ssid);
        if (frameSize > 0) {
            m_hardware->sendPacket(frameBuf, static_cast<uint32_t>(frameSize));
            OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Sent dynamic Wi-Fi config for SSID '%s'", cfg.ssid);
            m_oflog.writeHostLog(OPTIFI_LOG_LVL_INFO,
                                 OPTIFI_LOG_TAG_WIFI,
                                 OPTIFI_EVT_HOST_CONNECT_WIFI,
                                 static_cast<int32_t>(ssidLen),
                                 0,
                                 0);
        }
        std::memset(&cfg, 0, sizeof(cfg));
    }

    if (m_ipcServer->popPendingForgetWifi()) {
        uint8_t ctrlBuf[OPTIFI_HEADER_SIZE];
        const size_t frameSize = m_frameCodec.encodeControlFrame(
            CONTROL_OPCODE::FORGET_WIFI,
            1,
            ctrlBuf,
            sizeof(ctrlBuf));
        if (frameSize > 0) {
            m_hardware->sendPacket(ctrlBuf, static_cast<uint32_t>(frameSize));
            OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Sent Forget Saved Wi-Fi Control Packet");
            m_oflog.writeHostLog(OPTIFI_LOG_LVL_INFO,
                                 OPTIFI_LOG_TAG_WIFI,
                                 OPTIFI_EVT_HOST_FORGET_WIFI,
                                 0,
                                 0,
                                 0);
        }
    }
}

void BRIDGE_ENGINE::recordPacketMetrics(uint8_t directionByte,
                                        const char* direction,
                                        const PACKET_SUMMARY& summary,
                                        uint32_t bytes,
                                        uint64_t costUs) {
    // Hot Data-Plane: lock-free relaxed counters only (zero IPC/file blocking in hot loops).
    if (directionByte == 0) {
        m_hotTxPackets.fetch_add(1, std::memory_order_relaxed);
        m_hotTxBytes.fetch_add(bytes, std::memory_order_relaxed);
    } else {
        m_hotRxPackets.fetch_add(1, std::memory_order_relaxed);
        m_hotRxBytes.fetch_add(bytes, std::memory_order_relaxed);
    }

    const size_t protoIdx = static_cast<size_t>(summary.proto);
    if (protoIdx < 8U) {
        m_hotProtoCounts[protoIdx].fetch_add(1, std::memory_order_relaxed);
    }

    m_winPackets.fetch_add(1, std::memory_order_relaxed);
    m_winBytes.fetch_add(bytes, std::memory_order_relaxed);
    m_winLatencyUs.fetch_add(costUs, std::memory_order_relaxed);

    // Cold / On-Demand Diagnostics: only emitted when TRACE is active.
    if (!m_diagTraceEnabled.load(std::memory_order_relaxed)) {
        return;
    }

    OFLOG_LATENCY_SAMPLE_PAYLOAD sample{};
    sample.bytes = bytes;
    sample.costUs = static_cast<uint32_t>(costUs);
    sample.srcPort = summary.srcPort;
    sample.dstPort = summary.dstPort;
    sample.direction = directionByte;
    sample.proto = static_cast<uint8_t>(summary.proto);
    m_oflog.writeLatencySample(sample);

    bool emitUiEvent = false;
    {
        std::lock_guard<std::mutex> lock(m_diagMutex);
        const auto nowTp = std::chrono::steady_clock::now();
        const bool highValue = (summary.proto == PACKET_PROTO::ARP ||
                                summary.proto == PACKET_PROTO::ICMP ||
                                summary.proto == PACKET_PROTO::DNS);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            nowTp - m_lastPktEventTime).count();
        const uint64_t totalPkts = m_hotTxPackets.load(std::memory_order_relaxed)
                                 + m_hotRxPackets.load(std::memory_order_relaxed);

        if (highValue || elapsedMs >= 100 || totalPkts <= 8) {
            m_lastPktEventTime = nowTp;
            emitUiEvent = true;
        }
    }

    if (emitUiEvent) {
        char evBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        if (IPC_CODEC::formatPacketEvent(evBuf,
                                         sizeof(evBuf),
                                         direction,
                                         PACKET_PROCESSOR::protoName(summary.proto),
                                         bytes,
                                         summary.srcPort,
                                         summary.dstPort) > 0) {
            m_ipcServer->broadcastMessage(evBuf);
        }
    }
}

bool BRIDGE_ENGINE::pumpAdapterToUsb(bool debugLoop) {
    bool hasOsPacket = false;
    size_t txBatchOffset = 0;

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "reading adapter");
    }

    for (int osReadCount = 0; osReadCount < OPTIFI_ADAPTER_READ_BATCH_LIMIT; osReadCount++) {
        m_debugStage.store(ENGINE_STAGE::ADAPTER_READ, std::memory_order_relaxed);
        uint32_t packetSize = 0;
        uint8_t* rawPacket = m_adapter->readPacket(&packetSize);

        if (!rawPacket || packetSize < OPTIFI_MIN_ETH_FRAME_SIZE) {
            break;
        }

        hasOsPacket = true;
        if (packetSize > OPTIFI_MAX_PAYLOAD_SIZE ||
            (packetSize + OPTIFI_HEADER_SIZE) > sizeof(m_usbTxBuf)) {
            m_hotDroppedPackets.fetch_add(1, std::memory_order_relaxed);
            m_oflog.writeHostLog(OPTIFI_LOG_LVL_ERR,
                                 OPTIFI_LOG_TAG_NET,
                                 OPTIFI_EVT_HOST_PKT_DROP,
                                 static_cast<int32_t>(packetSize),
                                 0,
                                 0);
            m_adapter->releasePacket(rawPacket);
            continue;
        }

        if (txBatchOffset + OPTIFI_HEADER_SIZE + packetSize > sizeof(m_usbTxBuf)) {
            m_debugStage.store(ENGINE_STAGE::USB_SEND, std::memory_order_relaxed);
            m_hardware->sendPacket(m_usbTxBuf, static_cast<uint32_t>(txBatchOffset));
            txBatchOffset = 0;
        }

        const auto startTp = std::chrono::steady_clock::now();
        const PACKET_SUMMARY summary = m_packetProcessor.classifyEthernetFrame(rawPacket, packetSize);
        const size_t encodedSize = m_frameCodec.encodeDataFrame(
            rawPacket,
            static_cast<uint16_t>(packetSize),
            m_usbTxBuf + txBatchOffset,
            sizeof(m_usbTxBuf) - txBatchOffset);

        if (encodedSize > 0) {
            txBatchOffset += encodedSize;
            const auto costRaw = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - startTp).count();
            const uint64_t costUs = costRaw > 0 ? static_cast<uint64_t>(costRaw) : 1ULL;
            recordPacketMetrics(0, "TX", summary, packetSize, costUs);
        }
        m_adapter->releasePacket(rawPacket);
    }

    if (txBatchOffset > 0) {
        m_debugStage.store(ENGINE_STAGE::USB_SEND, std::memory_order_relaxed);
        m_hardware->sendPacket(m_usbTxBuf, static_cast<uint32_t>(txBatchOffset));
    }

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "adapter done");
    }

    return hasOsPacket;
}

bool BRIDGE_ENGINE::pumpUsbToAdapter(bool debugLoop) {
    bool hasUsbPacket = false;

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "reading usb");
    }

    for (int i = 0; i < OPTIFI_USB_READ_BATCH_LIMIT; i++) {
        m_debugStage.store(ENGINE_STAGE::USB_READ, std::memory_order_relaxed);
        const int hwRead = m_hardware->readPacket(m_hwReadBuf, sizeof(m_hwReadBuf));
        if (hwRead <= 0) {
            break;
        }

        hasUsbPacket = true;
        m_frameCodec.feedBytes(m_hwReadBuf,
                               static_cast<size_t>(hwRead),
                               &BRIDGE_ENGINE::onUsbFrameDecoded,
                               this);
    }

    return hasUsbPacket;
}

int BRIDGE_ENGINE::getPollSleepUs(DRIVER_PRESET preset) const {
    switch (preset) {
    case DRIVER_PRESET::PERFORMANCE:
        return OPTIFI_SLEEP_PERFORMANCE_US;
    case DRIVER_PRESET::BATTERY:
        return OPTIFI_SLEEP_BATTERY_US;
    case DRIVER_PRESET::BALANCED:
    default:
        return OPTIFI_SLEEP_BALANCED_US;
    }
}

void BRIDGE_ENGINE::onUsbFrameDecoded(const DECODED_FRAME* frame, void* userData) {
    auto* self = static_cast<BRIDGE_ENGINE*>(userData);
    if (!self || !frame) {
        return;
    }

    if (frame->type == PACKET_TYPE::DATA) {
        const auto startTp = std::chrono::steady_clock::now();
        const PACKET_SUMMARY summary =
            self->m_packetProcessor.classifyEthernetFrame(frame->payload, frame->length);
        if (self->m_adapter->sendPacket(frame->payload, frame->length)) {
            const auto costRaw = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - startTp).count();
            const uint64_t costUs = costRaw > 0 ? static_cast<uint64_t>(costRaw) : 1ULL;
            self->recordPacketMetrics(1, "RX", summary, frame->length, costUs);
        } else {
            self->m_hotDroppedPackets.fetch_add(1, std::memory_order_relaxed);
        }
        return;
    }

    if (frame->type == PACKET_TYPE::LOG_BIN && frame->length == sizeof(OPTIFI_BIN_LOG_RECORD) && frame->payload) {
        OPTIFI_BIN_LOG_RECORD rec{};
        std::memcpy(&rec, frame->payload, sizeof(rec));
        self->m_oflog.writeEspLog(rec);
        return;
    }

    if (frame->type == PACKET_TYPE::WIFI_BIN && frame->length == sizeof(OPTIFI_BIN_WIFI_STATUS) && frame->payload) {
        OPTIFI_BIN_WIFI_STATUS wifi{};
        std::memcpy(&wifi, frame->payload, sizeof(wifi));
        wifi.ssid[sizeof(wifi.ssid) - 1] = '\0';
        self->m_oflog.writeWifiBin(wifi);

        char statusBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        if (IPC_CODEC::formatWifiStatus(statusBuf,
                                        sizeof(statusBuf),
                                        wifi.connected != 0,
                                        wifi.ssid,
                                        wifi.ip,
                                        wifi.rssi,
                                        wifi.lastReason,
                                        wifi.fwRx,
                                        wifi.fwTx) > 0) {
            std::lock_guard<std::mutex> lock(self->m_statsMutex);
            if (std::strcmp(self->m_lastWifiStatus, statusBuf) != 0) {
                std::snprintf(self->m_lastWifiStatus, sizeof(self->m_lastWifiStatus), "%s", statusBuf);
                OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "%s", statusBuf);
            }
            self->m_ipcServer->broadcastMessage(statusBuf);
        }
        return;
    }

    if (frame->type == PACKET_TYPE::SYS_BIN && frame->length == sizeof(OPTIFI_BIN_SYS_STATS) && frame->payload) {
        OPTIFI_BIN_SYS_STATS sys{};
        std::memcpy(&sys, frame->payload, sizeof(sys));
        self->m_oflog.writeSysBin(sys);

        char sysBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        if (IPC_CODEC::formatEspSys(sysBuf, sizeof(sysBuf), sys) > 0) {
            self->m_ipcServer->broadcastMessage(sysBuf);
        }
        return;
    }

    if (frame->type == PACKET_TYPE::SCAN_BIN && frame->length >= 2 && frame->payload) {
        const uint8_t rawCount = frame->payload[0];
        const size_t maxByLen = (static_cast<size_t>(frame->length) - 2U) / sizeof(OPTIFI_BIN_SCAN_ENTRY);
        uint8_t count = (rawCount <= maxByLen) ? rawCount : static_cast<uint8_t>(maxByLen);
        if (count > 16U) {
            count = 16U;
        }
        OPTIFI_BIN_SCAN_ENTRY entries[16]{};
        for (uint8_t i = 0; i < count; i++) {
            std::memcpy(&entries[i],
                        frame->payload + 2U + static_cast<size_t>(i) * sizeof(OPTIFI_BIN_SCAN_ENTRY),
                        sizeof(OPTIFI_BIN_SCAN_ENTRY));
            entries[i].ssid[sizeof(entries[i].ssid) - 1] = '\0';
        }

        char scanBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        if (IPC_CODEC::formatWifiScan(scanBuf, sizeof(scanBuf), entries, count) > 0) {
            self->m_ipcServer->broadcastMessage(scanBuf);
        }

        char csvBuf[512]{};
        size_t csvPos = 0;
        for (uint8_t i = 0; i < count; i++) {
            if (entries[i].ssid[0] == '\0') {
                continue;
            }
            const int n = std::snprintf(csvBuf + csvPos,
                                        sizeof(csvBuf) - csvPos,
                                        "%s%s",
                                        csvPos > 0 ? "," : "",
                                        entries[i].ssid);
            if (n < 0 || csvPos + static_cast<size_t>(n) >= sizeof(csvBuf)) {
                break;
            }
            csvPos += static_cast<size_t>(n);
        }
        self->m_oflog.writeWifiList(csvBuf, static_cast<uint16_t>(csvPos));
        return;
    }

    if (frame->type == PACKET_TYPE::STATUS && frame->length > 0 && frame->payload) {
        char statusBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        const size_t copyLen = (frame->length < sizeof(statusBuf) - 1)
            ? frame->length
            : (sizeof(statusBuf) - 1);
        std::memcpy(statusBuf, frame->payload, copyLen);
        statusBuf[copyLen] = '\0';
        if (std::strncmp(statusBuf, "WIFI_LIST|", 10) == 0) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "%s", statusBuf);
            self->m_oflog.writeWifiList(statusBuf + 10, static_cast<uint16_t>(copyLen - 10));
        } else if (std::strncmp(statusBuf, "WIFI_STATUS|", 12) == 0) {
            std::lock_guard<std::mutex> lock(self->m_statsMutex);
            if (std::strcmp(self->m_lastWifiStatus, statusBuf) != 0) {
                std::snprintf(self->m_lastWifiStatus, sizeof(self->m_lastWifiStatus), "%s", statusBuf);
                OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "%s", statusBuf);
            }
        }
        self->m_ipcServer->broadcastMessage(statusBuf);
    }
}

const char* BRIDGE_ENGINE::stageName(ENGINE_STAGE stage) {
    switch (stage) {
    case ENGINE_STAGE::STARTUP:      return "startup";
    case ENGINE_STAGE::LOOP_TOP:     return "loop-top";
    case ENGINE_STAGE::ADAPTER_READ: return "adapter-read";
    case ENGINE_STAGE::USB_SEND:     return "usb-send";
    case ENGINE_STAGE::USB_READ:     return "usb-read";
    case ENGINE_STAGE::IPC_WRITE:    return "ipc-write";
    case ENGINE_STAGE::SLEEP:        return "sleep";
    default:                         return "unknown";
    }
}
