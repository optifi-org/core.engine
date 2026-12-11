/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>

#include "adapter/i_adapter.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include "engine/bridge_engine.h"
#include "hardware/i_hardware.h"
#include "ipc/i_ipc_server.h"
#include "ipc/ipc_protocol.h"
#include "network/packet_processor.h"
#include "protocol/opti_protocol.h"

struct CAPTURED_FRAMES {
    int count = 0;
    PACKET_TYPE lastType = PACKET_TYPE::DATA;
    uint16_t lastLength = 0;
    uint8_t lastPayload[OPTIFI_MAX_PAYLOAD_SIZE]{};
};

static void capture_frame_cb(const DECODED_FRAME* frame, void* userData) {
    auto* cap = static_cast<CAPTURED_FRAMES*>(userData);
    cap->count++;
    cap->lastType = frame->type;
    cap->lastLength = frame->length;
    std::memcpy(cap->lastPayload, frame->payload, frame->length);
}

class FAKE_ADAPTER : public I_ADAPTER {
public:
    bool initialize() override { return true; }
    bool startSession(uint32_t bufferSize) override {
        OPTIFI_UNUSED(bufferSize);
        return true;
    }
    void shutdown() override {}

    uint8_t* readPacket(uint32_t* outPacketSize) override {
        if (!hasPendingOsPacket) {
            return nullptr;
        }
        hasPendingOsPacket = false;
        *outPacketSize = osPacketSize;
        return osPacket;
    }

    void releasePacket(const uint8_t* packet) override {
        OPTIFI_UNUSED(packet);
    }

    bool sendPacket(const uint8_t* packet, uint32_t packetSize) override {
        if (packetSize > sizeof(lastReceivedFromUsb)) {
            return false;
        }
        rxCount++;
        lastReceivedFromUsbSize = packetSize;
        std::memcpy(lastReceivedFromUsb, packet, packetSize);
        return true;
    }

    bool hasPendingOsPacket = false;
    uint8_t osPacket[64]{};
    uint32_t osPacketSize = 0;

    int rxCount = 0;
    uint8_t lastReceivedFromUsb[256]{};
    uint32_t lastReceivedFromUsbSize = 0;
};

class FAKE_HARDWARE : public I_HARDWARE {
public:
    bool initialize() override {
        connected = true;
        return true;
    }

    void sendPacket(const uint8_t* data, uint32_t size) override {
        txCount++;
        lastTxSize = size;
        if (size <= sizeof(lastTxData)) {
            std::memcpy(lastTxData, data, size);
        }
    }

    int readPacket(uint8_t* buffer, uint32_t maxSize) override {
        if (!hasPendingUsbChunk || pendingUsbSize > maxSize) {
            return 0;
        }
        hasPendingUsbChunk = false;
        std::memcpy(buffer, pendingUsbChunk, pendingUsbSize);
        return static_cast<int>(pendingUsbSize);
    }

    bool isConnected() const override { return connected; }
    void disconnect() override { connected = false; }

    bool connected = true;
    int txCount = 0;
    uint32_t lastTxSize = 0;
    uint8_t lastTxData[256]{};

    bool hasPendingUsbChunk = false;
    uint8_t pendingUsbChunk[256]{};
    uint32_t pendingUsbSize = 0;
};

class FAKE_IPC_SERVER : public I_IPC_SERVER {
public:
    bool startListening() override { return true; }
    void stopListening() override {}
    DRIVER_PRESET getCurrentPreset() const override { return preset; }
    bool hasPendingScan() override { return pendingScan; }
    void clearPendingScan() override { pendingScan = false; }

    bool broadcastTelemetry(uint64_t cpuCostUs, size_t packetSizeBytes) override {
        OPTIFI_UNUSED(cpuCostUs);
        OPTIFI_UNUSED(packetSizeBytes);
        telemetryCount++;
        return true;
    }

    bool broadcastMessage(const char* msg) override {
        OPTIFI_UNUSED(msg);
        msgCount++;
        return true;
    }

    DRIVER_PRESET preset = DRIVER_PRESET::BALANCED;
    bool pendingScan = false;
    int telemetryCount = 0;
    int msgCount = 0;
};

static void test_opti_protocol() {
    OPTI_FRAME_CODEC codec;
    uint8_t encoded[128]{};
    uint8_t payload[20]{};
    for (uint8_t i = 0; i < 20; i++) {
        payload[i] = static_cast<uint8_t>(i + 1);
    }

    const size_t total = codec.encodeDataFrame(payload, 20, encoded, sizeof(encoded));
    assert(total == OPTIFI_HEADER_SIZE + 20);
    assert(encoded[0] == 'O' && encoded[1] == 'P' && encoded[2] == 'T' && encoded[3] == 'I');
    assert(encoded[4] == OPTIFI_PKT_DATA);
    assert(encoded[5] == 20 && encoded[6] == 0);

    // Feed garbage bytes (including trailing 'O') then feed encoded frame in two split chunks
    CAPTURED_FRAMES cap;
    const uint8_t noise[3] = {0xAA, 0xBB, 'O'};
    codec.feedBytes(noise, sizeof(noise), &capture_frame_cb, &cap);
    codec.feedBytes(encoded, 5, &capture_frame_cb, &cap);
    assert(cap.count == 0);
    codec.feedBytes(encoded + 5, total - 5, &capture_frame_cb, &cap);
    assert(cap.count == 1);
    assert(cap.lastType == PACKET_TYPE::DATA);
    assert(cap.lastLength == 20);
    assert(std::memcmp(cap.lastPayload, payload, 20) == 0);

    // Oversized frame should be rejected cleanly and recover for next valid frame
    uint8_t badHeader[OPTIFI_HEADER_SIZE] = {'O', 'P', 'T', 'I', 0x00, 0xFF, 0x7F};
    codec.feedBytes(badHeader, sizeof(badHeader), &capture_frame_cb, &cap);
    codec.feedBytes(encoded, total, &capture_frame_cb, &cap);
    assert(cap.count == 2);

    // Control frame encoding
    uint8_t ctrl[OPTIFI_HEADER_SIZE]{};
    const size_t ctrlLen = codec.encodeControlFrame(
        CONTROL_OPCODE::SET_MODE,
        static_cast<uint8_t>(DRIVER_PRESET::PERFORMANCE),
        ctrl,
        sizeof(ctrl));
    assert(ctrlLen == OPTIFI_HEADER_SIZE);
    assert(ctrl[4] == OPTIFI_PKT_CONTROL);
    assert(ctrl[5] == OPTIFI_CTRL_SET_MODE);
    assert(ctrl[6] == static_cast<uint8_t>(DRIVER_PRESET::PERFORMANCE));
}

static void test_ipc_codec() {
    IPC_COMMAND cmd{};
    assert(IPC_CODEC::parseCommand("SET_BATTERY\n", &cmd));
    assert(cmd.type == IPC_COMMAND_TYPE::SET_PRESET);
    assert(cmd.preset == DRIVER_PRESET::BATTERY);

    assert(IPC_CODEC::parseCommand("SET_PERFORMANCE", &cmd));
    assert(cmd.type == IPC_COMMAND_TYPE::SET_PRESET);
    assert(cmd.preset == DRIVER_PRESET::PERFORMANCE);

    assert(IPC_CODEC::parseCommand("SET_BALANCED", &cmd));
    assert(cmd.type == IPC_COMMAND_TYPE::SET_PRESET);
    assert(cmd.preset == DRIVER_PRESET::BALANCED);

    assert(IPC_CODEC::parseCommand("SCAN_WIFI", &cmd));
    assert(cmd.type == IPC_COMMAND_TYPE::SCAN_WIFI);

    assert(!IPC_CODEC::parseCommand("UNKNOWN_CMD", &cmd));

    char buf[128];
    assert(IPC_CODEC::formatTelemetry(buf, sizeof(buf), 50, 128) > 0);
    assert(std::strcmp(buf, "TELEMETRY|128|50\n") == 0);

    assert(IPC_CODEC::formatBridgeStats(buf, sizeof(buf), 10, 20, 32) > 0);
    assert(std::strcmp(buf, "BRIDGE_STATS|10|20|32") == 0);

    assert(IPC_CODEC::formatPacketStats(buf, sizeof(buf), 100, 200, 1, 2, 3, 4, 5, 6, 7, 8, true) > 0);
    assert(std::strcmp(buf, "PKT_STATS|100|200|1|2|3|4|5|6|7|8|1") == 0);

    assert(IPC_CODEC::formatPacketEvent(buf, sizeof(buf), "TX", "DNS", 74, 53000, 53) > 0);
    assert(std::strcmp(buf, "PKT_EVENT|TX|DNS|74|53000|53") == 0);
}

static void test_packet_processor() {
    PACKET_PROCESSOR proc;
    uint8_t icmpReq[34]{};
    icmpReq[0] = 0x45; // IPv4, IHL=5 (20 bytes)
    icmpReq[9] = 0x01; // ICMP
    icmpReq[12] = 10; icmpReq[13] = 0; icmpReq[14] = 0; icmpReq[15] = 1;
    icmpReq[16] = 10; icmpReq[17] = 0; icmpReq[18] = 0; icmpReq[19] = 2;
    icmpReq[20] = 0x08; // Echo request

    assert(proc.isIpv4(icmpReq, sizeof(icmpReq)));
    assert(proc.isIcmpEchoRequest(icmpReq, sizeof(icmpReq)));

    uint8_t reply[64]{};
    uint32_t replySize = 0;
    assert(proc.createIcmpReply(icmpReq, sizeof(icmpReq), reply, sizeof(reply), &replySize));
    assert(replySize == sizeof(icmpReq));
    assert(reply[20] == 0x00); // Echo reply
    assert(reply[12] == 10 && reply[15] == 2); // Swapped source/dest
    assert(reply[16] == 10 && reply[19] == 1);

    // Ethernet ARP + IPv4 UDP/DNS classification
    uint8_t arpFrame[42]{};
    arpFrame[12] = 0x08;
    arpFrame[13] = 0x06;
    assert(proc.classifyEthernetFrame(arpFrame, sizeof(arpFrame)).proto == PACKET_PROTO::ARP);

    uint8_t dnsFrame[42]{};
    dnsFrame[12] = 0x08;
    dnsFrame[13] = 0x00;
    dnsFrame[14] = 0x45; // IPv4 IHL=20
    dnsFrame[23] = 0x11; // UDP
    dnsFrame[34] = 0xD4; dnsFrame[35] = 0x31; // src port 54321
    dnsFrame[36] = 0x00; dnsFrame[37] = 53;   // dst port 53 (DNS)
    const PACKET_SUMMARY dnsSum = proc.classifyEthernetFrame(dnsFrame, sizeof(dnsFrame));
    assert(dnsSum.proto == PACKET_PROTO::DNS);
    assert(dnsSum.dstPort == 53);
}

static void test_bridge_engine_step() {
    auto adapter = std::make_unique<FAKE_ADAPTER>();
    auto hardware = std::make_unique<FAKE_HARDWARE>();
    auto ipc = std::make_unique<FAKE_IPC_SERVER>();

    FAKE_ADAPTER* adapterPtr = adapter.get();
    FAKE_HARDWARE* hwPtr = hardware.get();
    FAKE_IPC_SERVER* ipcPtr = ipc.get();

    BRIDGE_ENGINE engine(std::move(adapter),
                         std::move(hardware),
                         std::move(ipc),
                         "/tmp/test_optifi.sock");
    assert(engine.initialize());

    // Queue an OS -> USB packet (must be >= 14 bytes Ethernet min)
    adapterPtr->hasPendingOsPacket = true;
    adapterPtr->osPacketSize = 16;
    std::memset(adapterPtr->osPacket, 0x5A, 16);

    // Queue a USB -> OS OPTI frame
    OPTI_FRAME_CODEC codec;
    uint8_t usbPayload[16];
    std::memset(usbPayload, 0xA5, sizeof(usbPayload));
    hwPtr->pendingUsbSize = static_cast<uint32_t>(codec.encodeDataFrame(
        usbPayload, sizeof(usbPayload), hwPtr->pendingUsbChunk, sizeof(hwPtr->pendingUsbChunk)));
    hwPtr->hasPendingUsbChunk = true;

    // Trigger a preset change and a WiFi scan request as well
    ipcPtr->preset = DRIVER_PRESET::PERFORMANCE;
    ipcPtr->pendingScan = true;

    engine.stepOnce();

    // 2 control packets (SET_MODE + SCAN_WIFI) + 1 data packet sent to hardware
    assert(hwPtr->txCount == 3);
    assert(!ipcPtr->pendingScan);
    assert(engine.getStats().txPackets == 1);
    assert(engine.getStats().rxPackets == 1);
    assert(engine.getStats().txBytes == 16);
    assert(engine.getStats().rxBytes == 16);
    assert(adapterPtr->rxCount == 1);
    assert(adapterPtr->lastReceivedFromUsbSize == 16);
    assert(adapterPtr->lastReceivedFromUsb[0] == 0xA5);
    assert(ipcPtr->telemetryCount == 2);
}

int main() {
    test_opti_protocol();
    test_ipc_codec();
    test_packet_processor();
    test_bridge_engine_step();
    std::printf("[TEST] All core unit tests passed.\n");
    return 0;
}
