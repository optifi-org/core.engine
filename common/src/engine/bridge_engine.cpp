/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "engine/bridge_engine.h"
#include "ipc/ipc_protocol.h"
#include <chrono>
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
    stopWatchdog();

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

bool BRIDGE_ENGINE::initialize() {
    if (!m_ipcServer || !m_hardware || !m_adapter) {
        return false;
    }

    if (m_ipcServer->startListening()) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_IPC, "Server listening on %s", m_ipcPath ? m_ipcPath : "");
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Initializing hardware...");
    if (!m_hardware->initialize()) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_CORE, "Hardware initialization failed!");
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "Initializing network adapter...");
    if (!m_adapter->initialize() || !m_adapter->startSession(OPTIFI_SESSION_BUFFER_SIZE)) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_CORE, "CRITICAL: Failed to initialize adapter! (Try running with sudo)");
        return false;
    }

    m_lastPreset = m_ipcServer->getCurrentPreset();
    m_lastLogTime = std::time(nullptr);
    m_lastHwRetry = 0;

    OPTIFI_LOG_INFO(OPTIFI_TAG_CORE, "--- Core Engine Online and Polling ---");
    return true;
}

void BRIDGE_ENGINE::run() {
    m_running.store(true);
    startWatchdog();

    while (m_running.load()) {
        stepOnce();
    }

    stopWatchdog();
}

void BRIDGE_ENGINE::stop() {
    m_running.store(false);
}

void BRIDGE_ENGINE::stepOnce() {
    m_debugStage.store(ENGINE_STAGE::LOOP_TOP);
    const std::time_t now = std::time(nullptr);
    const bool debugLoop = (m_debugLoopCount < OPTIFI_DEBUG_LOOP_LOG_LIMIT);

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "tick %d", m_debugLoopCount);
    }

    publishPeriodicStats(now);
    checkHardwareReconnect(now);
    syncPowerPreset();
    syncScanRequest();

    const DRIVER_PRESET currentPreset = m_ipcServer->getCurrentPreset();
    const int sleepUs = getPollSleepUs(currentPreset);

    const bool hasOsPacket = pumpAdapterToUsb(debugLoop);
    const bool hasUsbPacket = pumpUsbToAdapter(debugLoop);

    if (!hasOsPacket && !hasUsbPacket && sleepUs > 0) {
        m_debugStage.store(ENGINE_STAGE::SLEEP);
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

void BRIDGE_ENGINE::startWatchdog() {
    if (m_watchdogThread.joinable()) {
        return;
    }
    m_watchdogThread = std::thread(&BRIDGE_ENGINE::watchdogLoop, this);
}

void BRIDGE_ENGINE::stopWatchdog() {
    if (m_watchdogThread.joinable()) {
        m_watchdogThread.join();
    }
}

void BRIDGE_ENGINE::watchdogLoop() {
    while (m_running.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(OPTIFI_WATCHDOG_INTERVAL_SEC));
        OPTIFI_LOG_INFO(OPTIFI_TAG_WATCHDOG, "stage=%s", stageName(m_debugStage.load()));
    }
}

void BRIDGE_ENGINE::publishPeriodicStats(std::time_t now) {
    if (now - m_lastLogTime < OPTIFI_STATS_INTERVAL_SEC) {
        return;
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_STATS,
                    "TX: %llu packets | RX: %llu packets",
                    static_cast<unsigned long long>(m_stats.txPackets),
                    static_cast<unsigned long long>(m_stats.rxPackets));

    m_debugStage.store(ENGINE_STAGE::IPC_WRITE);
    char statsMsg[OPTIFI_IPC_MSG_BUF_SIZE];
    if (IPC_CODEC::formatBridgeStats(statsMsg,
                                     sizeof(statsMsg),
                                     m_stats.txPackets,
                                     m_stats.rxPackets,
                                     OPTIFI_DEFAULT_CREDITS) > 0) {
        m_ipcServer->broadcastMessage(statsMsg);
    }
    if (IPC_CODEC::formatPacketStats(statsMsg,
                                     sizeof(statsMsg),
                                     m_stats.txBytes,
                                     m_stats.rxBytes,
                                     m_stats.arpPackets,
                                     m_stats.icmpPackets,
                                     m_stats.tcpPackets,
                                     m_stats.udpPackets,
                                     m_stats.dnsPackets,
                                     m_stats.ipv6Packets,
                                     m_stats.otherPackets,
                                     m_stats.droppedPackets,
                                     m_hardware->isConnected()) > 0) {
        m_ipcServer->broadcastMessage(statsMsg);
    }
    if (IPC_CODEC::formatHwStatus(statsMsg, sizeof(statsMsg), m_hardware->isConnected()) > 0) {
        m_ipcServer->broadcastMessage(statsMsg);
    }
    m_lastLogTime = now;
}

void BRIDGE_ENGINE::checkHardwareReconnect(std::time_t now) {
    if (!m_hardware->isConnected() && (now - m_lastHwRetry >= OPTIFI_HW_RECONNECT_INTERVAL_SEC)) {
        if (m_hardware->initialize()) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_USB, "Hardware successfully RECONNECTED.");
        }
        m_lastHwRetry = now;
    }
}

void BRIDGE_ENGINE::syncPowerPreset() {
    const DRIVER_PRESET currentPreset = m_ipcServer->getCurrentPreset();
    if (currentPreset == m_lastPreset) {
        return;
    }

    uint8_t ctrlBuf[OPTIFI_HEADER_SIZE];
    const size_t frameSize = m_frameCodec.encodeControlFrame(
        CONTROL_OPCODE::SET_MODE,
        static_cast<uint8_t>(currentPreset),
        ctrlBuf,
        sizeof(ctrlBuf));

    if (frameSize > 0) {
        m_hardware->sendPacket(ctrlBuf, static_cast<uint32_t>(frameSize));
        OPTIFI_LOG_INFO(OPTIFI_TAG_CORE,
                        "Sent Power Mode Control Packet: %d",
                        static_cast<int>(currentPreset));
    }
    m_lastPreset = currentPreset;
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
    }
    m_ipcServer->clearPendingScan();
}

void BRIDGE_ENGINE::recordPacketSummary(const char* direction,
                                          const PACKET_SUMMARY& summary,
                                          uint32_t bytes) {
    switch (summary.proto) {
    case PACKET_PROTO::ARP:  m_stats.arpPackets++; break;
    case PACKET_PROTO::ICMP: m_stats.icmpPackets++; break;
    case PACKET_PROTO::TCP:  m_stats.tcpPackets++; break;
    case PACKET_PROTO::UDP:  m_stats.udpPackets++; break;
    case PACKET_PROTO::DNS:  m_stats.dnsPackets++; break;
    case PACKET_PROTO::IPV6: m_stats.ipv6Packets++; break;
    case PACKET_PROTO::IPV4:
    case PACKET_PROTO::OTHER:
    default:                 m_stats.otherPackets++; break;
    }

    const auto nowTp = std::chrono::steady_clock::now();
    const bool highValue = (summary.proto == PACKET_PROTO::ARP ||
                            summary.proto == PACKET_PROTO::ICMP ||
                            summary.proto == PACKET_PROTO::DNS);
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        nowTp - m_lastPktEventTime).count();

    if (highValue || elapsedMs >= 100 || (m_stats.txPackets + m_stats.rxPackets) <= 8) {
        char evBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        if (IPC_CODEC::formatPacketEvent(evBuf,
                                         sizeof(evBuf),
                                         direction,
                                         PACKET_PROCESSOR::protoName(summary.proto),
                                         bytes,
                                         summary.srcPort,
                                         summary.dstPort) > 0) {
            m_ipcServer->broadcastMessage(evBuf);
            m_lastPktEventTime = nowTp;
        }
    }
}

bool BRIDGE_ENGINE::pumpAdapterToUsb(bool debugLoop) {
    bool hasOsPacket = false;

    if (debugLoop) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_LOOP, "reading adapter");
    }

    for (int osReadCount = 0; osReadCount < OPTIFI_ADAPTER_READ_BATCH_LIMIT; osReadCount++) {
        m_debugStage.store(ENGINE_STAGE::ADAPTER_READ);
        uint32_t packetSize = 0;
        uint8_t* rawPacket = m_adapter->readPacket(&packetSize);

        if (!rawPacket || packetSize < OPTIFI_MIN_ETH_FRAME_SIZE) {
            break;
        }

        hasOsPacket = true;
        if (packetSize > OPTIFI_MAX_PAYLOAD_SIZE ||
            (packetSize + OPTIFI_HEADER_SIZE) > sizeof(m_usbTxBuf)) {
            m_stats.droppedPackets++;
            OPTIFI_LOG_ERR(OPTIFI_TAG_TAP_TO_USB, "Dropping oversize packet: %u bytes", packetSize);
            m_adapter->releasePacket(rawPacket);
            continue;
        }

        const auto startTp = std::chrono::steady_clock::now();
        const PACKET_SUMMARY summary = m_packetProcessor.classifyEthernetFrame(rawPacket, packetSize);
        const size_t encodedSize = m_frameCodec.encodeDataFrame(
            rawPacket,
            static_cast<uint16_t>(packetSize),
            m_usbTxBuf,
            sizeof(m_usbTxBuf));

        if (encodedSize > 0) {
            m_debugStage.store(ENGINE_STAGE::USB_SEND);
            m_hardware->sendPacket(m_usbTxBuf, static_cast<uint32_t>(encodedSize));

            const auto costRaw = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - startTp).count();
            const uint64_t costUs = costRaw > 0 ? static_cast<uint64_t>(costRaw) : 1ULL;

            m_stats.txPackets++;
            m_stats.txBytes += packetSize;
            m_debugStage.store(ENGINE_STAGE::IPC_WRITE);
            recordPacketSummary("TX", summary, packetSize);
            m_ipcServer->broadcastTelemetry(costUs, packetSize);
        }
        m_adapter->releasePacket(rawPacket);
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
        m_debugStage.store(ENGINE_STAGE::USB_READ);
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

            self->m_stats.rxPackets++;
            self->m_stats.rxBytes += frame->length;
            self->recordPacketSummary("RX", summary, frame->length);
            self->m_ipcServer->broadcastTelemetry(costUs, frame->length);
        } else {
            self->m_stats.droppedPackets++;
        }
    } else if (frame->type == PACKET_TYPE::STATUS && frame->length > 0 && frame->payload) {
        char statusBuf[OPTIFI_IPC_MSG_BUF_SIZE];
        const size_t copyLen = (frame->length < sizeof(statusBuf) - 1)
            ? frame->length
            : (sizeof(statusBuf) - 1);
        std::memcpy(statusBuf, frame->payload, copyLen);
        statusBuf[copyLen] = '\0';
        if (std::strncmp(statusBuf, "WIFI_LIST|", 10) == 0) {
            OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "%s", statusBuf);
        } else if (std::strncmp(statusBuf, "WIFI_STATUS|", 12) == 0 &&
                   std::strcmp(self->m_lastWifiStatus, statusBuf) != 0) {
            std::snprintf(self->m_lastWifiStatus, sizeof(self->m_lastWifiStatus), "%s", statusBuf);
            OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "%s", statusBuf);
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
