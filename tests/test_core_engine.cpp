/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#define TEST_CHECK(cond)                                                               \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "[TEST FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::abort();                                                              \
        }                                                                              \
    } while (0)

#include "adapter/i_adapter.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include "engine/bridge_engine.h"
#include "flash/esp_rom_flasher.h"
#include "hardware/i_hardware.h"
#include "ipc/i_ipc_server.h"
#include "ipc/ipc_protocol.h"
#include "network/packet_processor.h"
#include "protocol/opti_protocol.h"
#include "telemetry/oflog_writer.h"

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
    void maintainSession() override { maintainCount++; }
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
    int maintainCount = 0;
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
    uint8_t pendingUsbChunk[512]{};
    uint32_t pendingUsbSize = 0;
};

class FAKE_IPC_SERVER : public I_IPC_SERVER {
public:
    bool startListening() override { return true; }
    void stopListening() override {}
    DRIVER_PRESET getCurrentPreset() const override { return preset; }
    bool hasPendingScan() override { return pendingScan; }
    void clearPendingScan() override { pendingScan = false; }
    bool popPendingWifiConnect(char* outSsid, size_t ssidCap, char* outPass, size_t passCap) override {
        if (!pendingWifiConnect) return false;
        std::snprintf(outSsid, ssidCap, "%s", pendingWifiSsid.c_str());
        std::snprintf(outPass, passCap, "%s", pendingWifiPass.c_str());
        pendingWifiConnect = false;
        return true;
    }
    bool popPendingForgetWifi() override {
        const bool v = pendingForgetWifi;
        pendingForgetWifi = false;
        return v;
    }
    bool popPendingTraceMode(bool* outEnabled) override {
        if (!pendingTraceDirty) return false;
        pendingTraceDirty = false;
        if (outEnabled) *outEnabled = pendingTraceVal;
        return true;
    }
    bool popPendingShutdownBridge() override {
        const bool v = pendingShutdownBridge;
        pendingShutdownBridge = false;
        return v;
    }

    bool broadcastTelemetry(uint64_t cpuCostUs, size_t packetSizeBytes, uint64_t packetCount = 1) override {
        OPTIFI_UNUSED(cpuCostUs);
        lastTelemetryBytes = packetSizeBytes;
        lastTelemetryCount = packetCount;
        telemetryCount++;
        return true;
    }

    bool broadcastMessage(const char* msg) override {
        if (msg) {
            lastMsg = msg;
            messages.push_back(msg);
        }
        msgCount++;
        return true;
    }

    DRIVER_PRESET preset = DRIVER_PRESET::BALANCED;
    bool pendingScan = false;
    bool pendingWifiConnect = false;
    bool pendingForgetWifi = false;
    bool pendingTraceDirty = false;
    bool pendingTraceVal = false;
    bool pendingShutdownBridge = false;
    std::string pendingWifiSsid;
    std::string pendingWifiPass;
    int telemetryCount = 0;
    size_t lastTelemetryBytes = 0;
    uint64_t lastTelemetryCount = 0;
    int msgCount = 0;
    std::string lastMsg;
    std::vector<std::string> messages;
};

static void test_opti_protocol() {
    OPTI_FRAME_CODEC codec;
    uint8_t encoded[128]{};
    uint8_t payload[20]{};
    for (uint8_t i = 0; i < 20; i++) {
        payload[i] = static_cast<uint8_t>(i + 1);
    }

    const size_t total = codec.encodeDataFrame(payload, 20, encoded, sizeof(encoded));
    TEST_CHECK(total == OPTIFI_HEADER_SIZE + 20);
    TEST_CHECK(encoded[0] == 'O' && encoded[1] == 'P' && encoded[2] == 'T' && encoded[3] == 'I');
    TEST_CHECK(encoded[4] == OPTIFI_PKT_DATA);
    TEST_CHECK(encoded[5] == 20 && encoded[6] == 0);

    // Feed garbage bytes (including trailing 'O') then feed encoded frame in two split chunks
    CAPTURED_FRAMES cap;
    const uint8_t noise[3] = {0xAA, 0xBB, 'O'};
    codec.feedBytes(noise, sizeof(noise), &capture_frame_cb, &cap);
    codec.feedBytes(encoded, 5, &capture_frame_cb, &cap);
    TEST_CHECK(cap.count == 0);
    codec.feedBytes(encoded + 5, total - 5, &capture_frame_cb, &cap);
    TEST_CHECK(cap.count == 1);
    TEST_CHECK(cap.lastType == PACKET_TYPE::DATA);
    TEST_CHECK(cap.lastLength == 20);
    TEST_CHECK(std::memcmp(cap.lastPayload, payload, 20) == 0);

    // Oversized frame should be rejected cleanly and recover for next valid frame
    uint8_t badHeader[OPTIFI_HEADER_SIZE] = {'O', 'P', 'T', 'I', 0x00, 0xFF, 0x7F};
    codec.feedBytes(badHeader, sizeof(badHeader), &capture_frame_cb, &cap);
    codec.feedBytes(encoded, total, &capture_frame_cb, &cap);
    TEST_CHECK(cap.count == 2);

    // Control frame encoding
    uint8_t ctrl[OPTIFI_HEADER_SIZE]{};
    const size_t ctrlLen = codec.encodeControlFrame(
        CONTROL_OPCODE::SET_MODE,
        static_cast<uint8_t>(DRIVER_PRESET::PERFORMANCE),
        ctrl,
        sizeof(ctrl));
    TEST_CHECK(ctrlLen == OPTIFI_HEADER_SIZE);
    TEST_CHECK(ctrl[4] == OPTIFI_PKT_CONTROL);
    TEST_CHECK(ctrl[5] == OPTIFI_CTRL_SET_MODE);
    TEST_CHECK(ctrl[6] == static_cast<uint8_t>(DRIVER_PRESET::PERFORMANCE));
}

static void test_ipc_codec() {
    IPC_COMMAND cmd{};
    TEST_CHECK(IPC_CODEC::parseCommand("SET_BATTERY\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SET_PRESET);
    TEST_CHECK(cmd.preset == DRIVER_PRESET::BATTERY);

    TEST_CHECK(IPC_CODEC::parseCommand("SET_PERFORMANCE", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SET_PRESET);
    TEST_CHECK(cmd.preset == DRIVER_PRESET::PERFORMANCE);

    TEST_CHECK(IPC_CODEC::parseCommand("SET_BALANCED", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SET_PRESET);
    TEST_CHECK(cmd.preset == DRIVER_PRESET::BALANCED);

    TEST_CHECK(IPC_CODEC::parseCommand("SCAN_WIFI", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SCAN_WIFI);

    TEST_CHECK(IPC_CODEC::parseCommand("FORGET_WIFI\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::FORGET_WIFI);

    // "Lab WiFi" = 4c61622057694669, "p|a\ns" = 707c610a73
    TEST_CHECK(IPC_CODEC::parseCommand("CONNECT_WIFI|4c61622057694669|707c610a73\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::CONNECT_WIFI);
    TEST_CHECK(std::strcmp(cmd.ssid, "Lab WiFi") == 0);
    TEST_CHECK(std::strcmp(cmd.password, "p|a\ns") == 0);

    // Open Wi-Fi (empty passphrase hex)
    TEST_CHECK(IPC_CODEC::parseCommand("CONNECT_WIFI|4f70656e|\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::CONNECT_WIFI);
    TEST_CHECK(std::strcmp(cmd.ssid, "Open") == 0);
    TEST_CHECK(cmd.password[0] == '\0');

    TEST_CHECK(!IPC_CODEC::parseCommand("UNKNOWN_CMD", &cmd));

    TEST_CHECK(IPC_CODEC::parseCommand("SET_TRACE|1\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SET_TRACE);
    TEST_CHECK(cmd.traceEnabled);

    TEST_CHECK(IPC_CODEC::parseCommand("SET_TRACE|0\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SET_TRACE);
    TEST_CHECK(!cmd.traceEnabled);

    TEST_CHECK(IPC_CODEC::parseCommand("SHUTDOWN_BRIDGE\n", &cmd));
    TEST_CHECK(cmd.type == IPC_COMMAND_TYPE::SHUTDOWN_BRIDGE);
    {
        IPC_COMMAND_MAILBOX box;
        const char raw[] = "SHUTDOWN_BRIDGE\n";
        box.processBuffer(raw, sizeof(raw) - 1);
        TEST_CHECK(box.popPendingShutdownBridge());
        TEST_CHECK(!box.popPendingShutdownBridge());
    }

    char buf[256];
    TEST_CHECK(IPC_CODEC::formatTelemetry(buf, sizeof(buf), 50, 128) > 0);
    TEST_CHECK(std::strcmp(buf, "TELEMETRY|128|50\n") == 0);
    TEST_CHECK(IPC_CODEC::formatTelemetry(buf, sizeof(buf), 25, 1280, 10) > 0);
    TEST_CHECK(std::strcmp(buf, "TELEMETRY|1280|25|10\n") == 0);

    TEST_CHECK(IPC_CODEC::formatBridgeStats(buf, sizeof(buf), 10, 20, 32) > 0);
    TEST_CHECK(std::strcmp(buf, "BRIDGE_STATS|10|20|32") == 0);

    TEST_CHECK(IPC_CODEC::formatPacketStats(buf, sizeof(buf), 100, 200, 1, 2, 3, 4, 5, 6, 7, 8, true) > 0);
    TEST_CHECK(std::strcmp(buf, "PKT_STATS|100|200|1|2|3|4|5|6|7|8|1") == 0);

    TEST_CHECK(IPC_CODEC::formatPacketEvent(buf, sizeof(buf), "TX", "DNS", 74, 53000, 53) > 0);
    TEST_CHECK(std::strcmp(buf, "PKT_EVENT|TX|DNS|74|53000|53") == 0);

    const uint8_t ip[4] = {192, 168, 88, 2};
    TEST_CHECK(IPC_CODEC::formatWifiStatus(buf, sizeof(buf), true, "OptiNet", ip, -61, 0, 120, 95) > 0);
    TEST_CHECK(std::strcmp(buf, "WIFI_STATUS|1|OptiNet|192.168.88.2|-61|0|120|95") == 0);

    OPTIFI_BIN_SYS_STATS sysSample{};
    sysSample.intFree = 1000; sysSample.intTotal = 2000;
    sysSample.psramFree = 3000; sysSample.psramTotal = 4000;
    sysSample.appBytes = 500; sysSample.partBytes = 600; sysSample.flashBytes = 700;
    sysSample.cpuMhz = 240; sysSample.usbPoolFree = 90; sysSample.usbPoolTotal = 96;
    TEST_CHECK(IPC_CODEC::formatEspSys(buf, sizeof(buf), sysSample) > 0);
    TEST_CHECK(std::strncmp(buf, "ESP_SYS|1000|2000|3000|4000|500|600|700|", 40) == 0);

    OPTIFI_BIN_SCAN_ENTRY ap{};
    ap.rssi = -52;
    ap.channel = 6;
    ap.authmode = 3;
    ap.ssidLen = 3;
    std::snprintf(ap.ssid, sizeof(ap.ssid), "Opt");
    TEST_CHECK(IPC_CODEC::formatWifiScan(buf, sizeof(buf), &ap, 1) > 0);
    TEST_CHECK(std::strcmp(buf, "WIFI_SCAN|1|-52,6,3,4f7074") == 0);
}

static void test_packet_processor() {
    PACKET_PROCESSOR proc;
    uint8_t icmpReq[34]{};
    icmpReq[0] = 0x45; // IPv4, IHL=5 (20 bytes)
    icmpReq[9] = 0x01; // ICMP
    icmpReq[12] = 10; icmpReq[13] = 0; icmpReq[14] = 0; icmpReq[15] = 1;
    icmpReq[16] = 10; icmpReq[17] = 0; icmpReq[18] = 0; icmpReq[19] = 2;
    icmpReq[20] = 0x08; // Echo request

    TEST_CHECK(proc.isIpv4(icmpReq, sizeof(icmpReq)));
    TEST_CHECK(proc.isIcmpEchoRequest(icmpReq, sizeof(icmpReq)));

    uint8_t reply[64]{};
    uint32_t replySize = 0;
    TEST_CHECK(proc.createIcmpReply(icmpReq, sizeof(icmpReq), reply, sizeof(reply), &replySize));
    TEST_CHECK(replySize == sizeof(icmpReq));
    TEST_CHECK(reply[20] == 0x00); // Echo reply
    TEST_CHECK(reply[12] == 10 && reply[15] == 2); // Swapped source/dest
    TEST_CHECK(reply[16] == 10 && reply[19] == 1);

    // Ethernet ARP + IPv4 UDP/DNS classification
    uint8_t arpFrame[42]{};
    arpFrame[12] = 0x08;
    arpFrame[13] = 0x06;
    TEST_CHECK(proc.classifyEthernetFrame(arpFrame, sizeof(arpFrame)).proto == PACKET_PROTO::ARP);

    uint8_t dnsFrame[42]{};
    dnsFrame[12] = 0x08;
    dnsFrame[13] = 0x00;
    dnsFrame[14] = 0x45; // IPv4 IHL=20
    dnsFrame[23] = 0x11; // UDP
    dnsFrame[34] = 0xD4; dnsFrame[35] = 0x31; // src port 54321
    dnsFrame[36] = 0x00; dnsFrame[37] = 53;   // dst port 53 (DNS)
    const PACKET_SUMMARY dnsSum = proc.classifyEthernetFrame(dnsFrame, sizeof(dnsFrame));
    TEST_CHECK(dnsSum.proto == PACKET_PROTO::DNS);
    TEST_CHECK(dnsSum.dstPort == 53);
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
    TEST_CHECK(engine.initialize());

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
    TEST_CHECK(hwPtr->txCount == 3);
    TEST_CHECK(!ipcPtr->pendingScan);
    TEST_CHECK(engine.getStats().txPackets == 1);
    TEST_CHECK(engine.getStats().rxPackets == 1);
    TEST_CHECK(engine.getStats().txBytes == 16);
    TEST_CHECK(engine.getStats().rxBytes == 16);
    TEST_CHECK(adapterPtr->rxCount == 1);
    TEST_CHECK(adapterPtr->lastReceivedFromUsbSize == 16);
    TEST_CHECK(adapterPtr->lastReceivedFromUsb[0] == 0xA5);
    // Hot-path packets are batched cleanly into a single windowed IPC telemetry emission
    TEST_CHECK(ipcPtr->telemetryCount == 1);
    TEST_CHECK(ipcPtr->lastTelemetryCount == 2);
    TEST_CHECK(ipcPtr->lastTelemetryBytes == 32);
    // Toggle on-demand tracing ON -> emits PKT_EVENTs; toggling OFF stops them
    ipcPtr->messages.clear();
    ipcPtr->pendingTraceDirty = true;
    ipcPtr->pendingTraceVal = true;
    engine.stepOnce();
    adapterPtr->hasPendingOsPacket = true;
    adapterPtr->osPacketSize = 16;
    engine.stepOnce();
    bool sawPktEventOn = false;
    for (const auto& m : ipcPtr->messages) {
        if (m.rfind("PKT_EVENT|", 0) == 0) sawPktEventOn = true;
    }
    TEST_CHECK(sawPktEventOn);

    ipcPtr->messages.clear();
    ipcPtr->pendingTraceDirty = true;
    ipcPtr->pendingTraceVal = false;
    engine.stepOnce();
    adapterPtr->hasPendingOsPacket = true;
    adapterPtr->osPacketSize = 16;
    engine.stepOnce();
    bool sawPktEventOff = false;
    for (const auto& m : ipcPtr->messages) {
        if (m.rfind("PKT_EVENT|", 0) == 0) sawPktEventOff = true;
    }
    TEST_CHECK(!sawPktEventOff);
}

static size_t buildRawOptiFrame(uint8_t type, const void* payload, uint16_t len, uint8_t* out, size_t cap) {
    if (cap < OPTIFI_HEADER_SIZE + len) return 0;
    out[0] = 'O'; out[1] = 'P'; out[2] = 'T'; out[3] = 'I';
    out[4] = type;
    OPTIFI_PACK_U16_LE(&out[5], len);
    if (len > 0 && payload) {
        std::memcpy(out + OPTIFI_HEADER_SIZE, payload, len);
    }
    return OPTIFI_HEADER_SIZE + len;
}

static void test_binary_esp_telemetry_and_oflog() {
    const char* tmpPath = "optifi_unit_test.oflog";
    std::remove(tmpPath);

    auto adapter = std::make_unique<FAKE_ADAPTER>();
    auto hardware = std::make_unique<FAKE_HARDWARE>();
    auto ipc = std::make_unique<FAKE_IPC_SERVER>();

    FAKE_HARDWARE* hwPtr = hardware.get();
    FAKE_IPC_SERVER* ipcPtr = ipc.get();

    {
        BRIDGE_ENGINE engine(std::move(adapter), std::move(hardware), std::move(ipc), "/tmp/test_optifi.sock");
        engine.setOflogPath(tmpPath);
        TEST_CHECK(engine.initialize());

        OPTIFI_BIN_WIFI_STATUS wifi{};
        wifi.connected = 1;
        wifi.rssi = -59;
        wifi.ip[0] = 192; wifi.ip[1] = 168; wifi.ip[2] = 1; wifi.ip[3] = 44;
        wifi.fwRx = 42;
        wifi.fwTx = 84;
        std::snprintf(wifi.ssid, sizeof(wifi.ssid), "%s", "LabAP");

        OPTIFI_BIN_SYS_STATS sys{};
        sys.intFree = 180000; sys.intTotal = 340000;
        sys.intMinFree = 150000; sys.intLargestBlk = 110000; sys.dmaFree = 140000;
        sys.psramFree = 8000000; sys.psramTotal = 8388608; sys.psramMinFree = 7900000;
        sys.appBytes = 790000; sys.partBytes = 1048576; sys.flashBytes = 8388608;
        sys.uptimeMs = 12345; sys.cpuMhz = 240;
        sys.urxStackHwm = 2800; sys.utxStackHwm = 2600; sys.mainStackHwm = 4100;
        sys.usbPoolFree = 94; sys.usbPoolTotal = 96;
        sys.natActive = 5; sys.poolDrops = 0;
        sys.powerMode = 0; sys.wifiChannel = 6; sys.credSource = 2;

        OPTIFI_BIN_LOG_RECORD espLog{};
        espLog.tsMs = 1234;
        espLog.eventId = OPTIFI_EVT_ESP_USB_MODE;
        espLog.level = OPTIFI_LOG_LVL_INFO;
        espLog.tagId = OPTIFI_LOG_TAG_USB;
        espLog.args[0] = 0;

        uint8_t scanPayload[2 + sizeof(OPTIFI_BIN_SCAN_ENTRY)]{};
        scanPayload[0] = 1;
        OPTIFI_BIN_SCAN_ENTRY ap{};
        ap.rssi = -54; ap.channel = 11; ap.authmode = 3; ap.ssidLen = 5;
        std::snprintf(ap.ssid, sizeof(ap.ssid), "DynAP");
        std::memcpy(scanPayload + 2, &ap, sizeof(ap));

        uint8_t usbChunk[512]{};
        size_t pos = 0;
        pos += buildRawOptiFrame(OPTIFI_PKT_WIFI_BIN, &wifi, sizeof(wifi),
                                 usbChunk + pos, sizeof(usbChunk) - pos);
        pos += buildRawOptiFrame(OPTIFI_PKT_SYS_BIN, &sys, sizeof(sys),
                                 usbChunk + pos, sizeof(usbChunk) - pos);
        pos += buildRawOptiFrame(OPTIFI_PKT_LOG_BIN, &espLog, sizeof(espLog),
                                 usbChunk + pos, sizeof(usbChunk) - pos);
        pos += buildRawOptiFrame(OPTIFI_PKT_SCAN_BIN, scanPayload, sizeof(scanPayload),
                                 usbChunk + pos, sizeof(usbChunk) - pos);
        TEST_CHECK(pos <= sizeof(hwPtr->pendingUsbChunk));
        std::memcpy(hwPtr->pendingUsbChunk, usbChunk, pos);
        hwPtr->pendingUsbSize = static_cast<uint32_t>(pos);
        hwPtr->hasPendingUsbChunk = true;

        ipcPtr->pendingWifiConnect = true;
        ipcPtr->pendingWifiSsid = "DynAP";
        ipcPtr->pendingWifiPass = "Secret123";
        engine.stepOnce();

        bool sawWifi = false;
        bool sawSys = false;
        bool sawScan = false;
        for (const auto& m : ipcPtr->messages) {
            if (m == "WIFI_STATUS|1|LabAP|192.168.1.44|-59|0|42|84") sawWifi = true;
            if (m.rfind("ESP_SYS|180000|340000|8000000|8388608|790000|1048576|8388608|150000|110000|140000|7900000|12345|240|2800|2600|4100|94|96|5|0|0|6|2", 0) == 0) {
                sawSys = true;
            }
            if (m == "WIFI_SCAN|1|-54,11,3,44796e4150") sawScan = true;
        }
        TEST_CHECK(sawWifi);
        TEST_CHECK(sawSys);
        TEST_CHECK(sawScan);
        TEST_CHECK(hwPtr->txCount >= 1);
        TEST_CHECK(hwPtr->lastTxSize == OPTIFI_HEADER_SIZE + sizeof(OPTIFI_BIN_WIFI_CFG));
        TEST_CHECK(hwPtr->lastTxData[4] == OPTIFI_PKT_WIFI_CFG);
    }

    FILE* f = std::fopen(tmpPath, "rb");
    TEST_CHECK(f != nullptr);
    OFLOG_FILE_HEADER hdr{};
    TEST_CHECK(std::fread(&hdr, sizeof(hdr), 1, f) == 1);
    TEST_CHECK(hdr.magic[0] == 'O' && hdr.magic[1] == 'F' && hdr.magic[2] == 'L' && hdr.magic[3] == 'G');
    TEST_CHECK(hdr.version == 1);
    TEST_CHECK(hdr.headerSize == sizeof(OFLOG_FILE_HEADER));

    int recCount = 0;
    OFLOG_RECORD_HEADER recHdr{};
    while (std::fread(&recHdr, sizeof(recHdr), 1, f) == 1) {
        TEST_CHECK(recHdr.payloadLen <= 1024);
        std::vector<uint8_t> skip(recHdr.payloadLen);
        if (recHdr.payloadLen > 0) {
            TEST_CHECK(std::fread(skip.data(), recHdr.payloadLen, 1, f) == 1);
        }
        recCount++;
    }
    TEST_CHECK(recCount >= 4); // ENGINE_START + WIFI_STATUS + SYS_STATS + ESP LOG_EVENT
    std::fclose(f);
    std::remove(tmpPath);
}

static void test_reconnect_resyncs_preset_and_maintains_adapter() {
    auto adapter = std::make_unique<FAKE_ADAPTER>();
    auto hardware = std::make_unique<FAKE_HARDWARE>();
    auto ipc = std::make_unique<FAKE_IPC_SERVER>();
    FAKE_ADAPTER* adPtr = adapter.get();
    FAKE_HARDWARE* hwPtr = hardware.get();
    FAKE_IPC_SERVER* ipcPtr = ipc.get();

    BRIDGE_ENGINE engine(std::move(adapter), std::move(hardware), std::move(ipc), "/tmp/test_optifi.sock");
    TEST_CHECK(engine.initialize());

    ipcPtr->preset = DRIVER_PRESET::PERFORMANCE;
    engine.stepOnce();
    const int initialTxCount = hwPtr->txCount;
    TEST_CHECK(initialTxCount == 1);

    // Simulate USB disconnect followed by immediate re-enumeration
    hwPtr->connected = false;
    engine.stepOnce();
    TEST_CHECK(hwPtr->connected);
    TEST_CHECK(hwPtr->txCount == initialTxCount + 1);

    // After 1s stats cadence elapses, adapter session maintenance runs
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    engine.stepOnce();
    TEST_CHECK(adPtr->maintainCount >= 1);
}

static void test_shutdown_bridge_ipc_stops_engine() {
    auto adapter = std::make_unique<FAKE_ADAPTER>();
    auto hardware = std::make_unique<FAKE_HARDWARE>();
    auto ipc = std::make_unique<FAKE_IPC_SERVER>();
    FAKE_IPC_SERVER* ipcPtr = ipc.get();

    BRIDGE_ENGINE engine(std::move(adapter), std::move(hardware), std::move(ipc), "/tmp/test_optifi.sock");
    TEST_CHECK(engine.initialize());
    TEST_CHECK(!engine.isShutdownRequested());

    ipcPtr->pendingShutdownBridge = true;
    engine.stepOnce();

    TEST_CHECK(engine.isShutdownRequested());
    TEST_CHECK(!ipcPtr->pendingShutdownBridge);
    TEST_CHECK(ipcPtr->lastMsg.find("Shutting down bridge") != std::string::npos);
}

static void test_esp_rom_flasher_codec() {
    const uint8_t sample[4] = {0x11, 0x22, 0x33, 0x44};
    TEST_CHECK(ESP_ROM_FLASHER::computeChecksum(sample, sizeof(sample)) ==
               (ESP_ROM_FLASHER::CHECKSUM_MAGIC ^ 0x11U ^ 0x22U ^ 0x33U ^ 0x44U));

    const uint8_t raw[3] = {ESP_ROM_FLASHER::SLIP_END, 0x55, ESP_ROM_FLASHER::SLIP_ESC};
    const auto slip = ESP_ROM_FLASHER::slipEncode(raw, sizeof(raw));
    TEST_CHECK(slip.size() == 7);
    TEST_CHECK(slip[0] == ESP_ROM_FLASHER::SLIP_END);
    TEST_CHECK(slip[1] == ESP_ROM_FLASHER::SLIP_ESC && slip[2] == ESP_ROM_FLASHER::SLIP_ESC_END);
    TEST_CHECK(slip[3] == 0x55);
    TEST_CHECK(slip[4] == ESP_ROM_FLASHER::SLIP_ESC && slip[5] == ESP_ROM_FLASHER::SLIP_ESC_ESC);
    TEST_CHECK(slip[6] == ESP_ROM_FLASHER::SLIP_END);

    const auto beginPayload = ESP_ROM_FLASHER::buildFlashBeginPayload(4096, 4, 1024, 0x0);
    TEST_CHECK(beginPayload.size() == 20);
    TEST_CHECK(OPTIFI_READ_U32_LE(&beginPayload[0]) == 4096U);
    TEST_CHECK(OPTIFI_READ_U32_LE(&beginPayload[4]) == 4U);
    TEST_CHECK(OPTIFI_READ_U32_LE(&beginPayload[8]) == 1024U);
    TEST_CHECK(OPTIFI_READ_U32_LE(&beginPayload[12]) == 0U);
    TEST_CHECK(OPTIFI_READ_U32_LE(&beginPayload[16]) == 0U);

    const auto dataPayload = ESP_ROM_FLASHER::buildFlashDataPayload(sample, sizeof(sample), 7U);
    TEST_CHECK(dataPayload.size() == 20);
    TEST_CHECK(OPTIFI_READ_U32_LE(&dataPayload[0]) == 4U);
    TEST_CHECK(OPTIFI_READ_U32_LE(&dataPayload[4]) == 7U);
    TEST_CHECK(std::memcmp(&dataPayload[16], sample, sizeof(sample)) == 0);

    const auto endReboot = ESP_ROM_FLASHER::buildFlashEndPayload(true);
    TEST_CHECK(endReboot.size() == 4 && OPTIFI_READ_U32_LE(endReboot.data()) == 0U);

    const uint8_t okBody[12] = {
        0x01, ESP_ROM_FLASHER::CMD_SYNC, 0x04, 0x00, 0x07, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00
    };
    ESP_ROM_RESPONSE okResp{};
    TEST_CHECK(ESP_ROM_FLASHER::parseResponseFrame(okBody, sizeof(okBody), &okResp));
    TEST_CHECK(okResp.op == ESP_ROM_FLASHER::CMD_SYNC && okResp.value == 7U && okResp.ok);

    const uint8_t errBody[10] = {
        0x01, ESP_ROM_FLASHER::CMD_FLASH_BEGIN, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x05
    };
    ESP_ROM_RESPONSE errResp{};
    TEST_CHECK(ESP_ROM_FLASHER::parseResponseFrame(errBody, sizeof(errBody), &errResp));
    TEST_CHECK(!errResp.ok && errResp.status == 1 && errResp.error == 5);
}

static void test_esp_rom_flasher_port_ranking() {
    const std::vector<SERIAL_PORT_CANDIDATE> raw = {
        {"COM3", "\\Device\\BthModem0", 0},
        {"COM1", "\\Device\\Serial0", 0},
        {"COM6", "\\Device\\USBSER000", 0},
        {"COM4", "\\Device\\Silabser0", 0},
    };
    const auto ranked = ESP_ROM_FLASHER::rankSerialCandidates(raw);
    TEST_CHECK(ranked.size() == 3);
    TEST_CHECK(ranked[0].port == "COM4");
    TEST_CHECK(ranked[1].port == "COM6");
    TEST_CHECK(ranked[2].port == "COM1");
}

int main() {
    test_opti_protocol();
    test_ipc_codec();
    test_packet_processor();
    test_bridge_engine_step();
    test_binary_esp_telemetry_and_oflog();
    test_reconnect_resyncs_preset_and_maintains_adapter();
    test_shutdown_bridge_ipc_stops_engine();
    test_esp_rom_flasher_codec();
    test_esp_rom_flasher_port_ranking();
    std::printf("[TEST] All core unit tests passed.\n");
    return 0;
}
