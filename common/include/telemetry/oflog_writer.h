/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include "config/optifi_macros.h"
#include "protocol/opti_protocol.h"

enum class OFLOG_SOURCE : uint8_t {
    HOST_ENGINE = 0,
    ESP32_FIRMWARE = 1
};

enum class OFLOG_KIND : uint8_t {
    LOG_EVENT = 1,
    WIFI_STATUS = 2,
    SYS_STATS = 3,
    HOST_STATS = 4,
    LATENCY_SAMPLE = 5,
    WIFI_LIST = 6
};

#pragma pack(push, 1)
struct OFLOG_FILE_HEADER {
    char magic[4];
    uint16_t version;
    uint16_t headerSize;
    uint64_t startUnixMs;
};

struct OFLOG_RECORD_HEADER {
    uint32_t offsetMs;
    uint8_t source;
    uint8_t kind;
    uint16_t payloadLen;
};

struct OFLOG_HOST_STATS_PAYLOAD {
    uint64_t txPackets;
    uint64_t rxPackets;
    uint64_t txBytes;
    uint64_t rxBytes;
    uint64_t arpPackets;
    uint64_t icmpPackets;
    uint64_t tcpPackets;
    uint64_t udpPackets;
    uint64_t dnsPackets;
    uint64_t ipv6Packets;
    uint64_t otherPackets;
    uint64_t droppedPackets;
    uint8_t usbConnected;
};

struct OFLOG_LATENCY_SAMPLE_PAYLOAD {
    uint32_t bytes;
    uint32_t costUs;
    uint16_t srcPort;
    uint16_t dstPort;
    uint8_t direction;
    uint8_t proto;
};
#pragma pack(pop)

static_assert(sizeof(OFLOG_FILE_HEADER) == 16, "OFLOG_FILE_HEADER must be 16 bytes");
static_assert(sizeof(OFLOG_RECORD_HEADER) == 8, "OFLOG_RECORD_HEADER must be 8 bytes");
static_assert(sizeof(OFLOG_HOST_STATS_PAYLOAD) == 97, "OFLOG_HOST_STATS_PAYLOAD must be 97 bytes");
static_assert(sizeof(OFLOG_LATENCY_SAMPLE_PAYLOAD) == 14, "OFLOG_LATENCY_SAMPLE_PAYLOAD must be 14 bytes");

class OFLOG_WRITER {
public:
    OFLOG_WRITER() = default;
    ~OFLOG_WRITER();

    OPTIFI_NON_COPYABLE(OFLOG_WRITER);

    bool open(const char* path);
    void close();
    bool isOpen() const;
    void flush();

    void writeRecord(OFLOG_SOURCE source, OFLOG_KIND kind, const void* payload, uint16_t len);
    void writeHostLog(uint8_t level, uint8_t tagId, uint16_t eventId, int32_t arg0, int32_t arg1, int32_t arg2);
    void writeEspLog(const OPTIFI_BIN_LOG_RECORD& rec);
    void writeWifiBin(const OPTIFI_BIN_WIFI_STATUS& wifi);
    void writeSysBin(const OPTIFI_BIN_SYS_STATS& sys);
    void writeHostStats(const OFLOG_HOST_STATS_PAYLOAD& stats);
    void writeLatencySample(const OFLOG_LATENCY_SAMPLE_PAYLOAD& sample);
    void writeWifiList(const char* csv, uint16_t len);

private:
    uint32_t elapsedMs() const;

    FILE* m_file = nullptr;
    mutable std::mutex m_mutex;
    std::chrono::steady_clock::time_point m_startSteady{};
    char m_ioBuf[65536]{};
};
