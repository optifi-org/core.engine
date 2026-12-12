/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "telemetry/oflog_writer.h"
#include <cstring>

#ifndef _WIN32
#include <sys/stat.h>
#endif

OFLOG_WRITER::~OFLOG_WRITER() {
    close();
}

bool OFLOG_WRITER::open(const char* path) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file) {
        std::fflush(m_file);
        std::fclose(m_file);
        m_file = nullptr;
    }
    if (!path || path[0] == '\0') {
        return false;
    }

    m_file = std::fopen(path, "wb");
    if (!m_file) {
        return false;
    }

#ifndef _WIN32
    chmod(path, 0644);
#endif

    std::setvbuf(m_file, m_ioBuf, _IOFBF, sizeof(m_ioBuf));
    m_startSteady = std::chrono::steady_clock::now();

    const auto nowSys = std::chrono::system_clock::now();
    const uint64_t unixMs = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(nowSys.time_since_epoch()).count());

    OFLOG_FILE_HEADER hdr{};
    hdr.magic[0] = 'O';
    hdr.magic[1] = 'F';
    hdr.magic[2] = 'L';
    hdr.magic[3] = 'G';
    hdr.version = 1;
    hdr.headerSize = sizeof(OFLOG_FILE_HEADER);
    hdr.startUnixMs = unixMs;

    if (std::fwrite(&hdr, sizeof(hdr), 1, m_file) != 1) {
        std::fclose(m_file);
        m_file = nullptr;
        return false;
    }
    std::fflush(m_file);
    return true;
}

void OFLOG_WRITER::close() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file) {
        std::fflush(m_file);
        std::fclose(m_file);
        m_file = nullptr;
    }
}

bool OFLOG_WRITER::isOpen() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_file != nullptr;
}

void OFLOG_WRITER::flush() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file) {
        std::fflush(m_file);
    }
}

uint32_t OFLOG_WRITER::elapsedMs() const {
    const auto now = std::chrono::steady_clock::now();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_startSteady).count();
    return ms > 0 ? static_cast<uint32_t>(ms) : 0U;
}

void OFLOG_WRITER::writeRecord(OFLOG_SOURCE source, OFLOG_KIND kind, const void* payload, uint16_t len) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_file || (len > 0 && !payload)) {
        return;
    }

    OFLOG_RECORD_HEADER rec{};
    rec.offsetMs = elapsedMs();
    rec.source = static_cast<uint8_t>(source);
    rec.kind = static_cast<uint8_t>(kind);
    rec.payloadLen = len;

    std::fwrite(&rec, sizeof(rec), 1, m_file);
    if (len > 0) {
        std::fwrite(payload, len, 1, m_file);
    }
}

void OFLOG_WRITER::writeHostLog(uint8_t level,
                                uint8_t tagId,
                                uint16_t eventId,
                                int32_t arg0,
                                int32_t arg1,
                                int32_t arg2) {
    OPTIFI_BIN_LOG_RECORD rec{};
    rec.tsMs = elapsedMs();
    rec.eventId = eventId;
    rec.level = level;
    rec.tagId = tagId;
    rec.args[0] = arg0;
    rec.args[1] = arg1;
    rec.args[2] = arg2;
    writeRecord(OFLOG_SOURCE::HOST_ENGINE, OFLOG_KIND::LOG_EVENT, &rec, sizeof(rec));
}

void OFLOG_WRITER::writeEspLog(const OPTIFI_BIN_LOG_RECORD& rec) {
    writeRecord(OFLOG_SOURCE::ESP32_FIRMWARE, OFLOG_KIND::LOG_EVENT, &rec, sizeof(rec));
}

void OFLOG_WRITER::writeWifiBin(const OPTIFI_BIN_WIFI_STATUS& wifi) {
    writeRecord(OFLOG_SOURCE::ESP32_FIRMWARE, OFLOG_KIND::WIFI_STATUS, &wifi, sizeof(wifi));
}

void OFLOG_WRITER::writeSysBin(const OPTIFI_BIN_SYS_STATS& sys) {
    writeRecord(OFLOG_SOURCE::ESP32_FIRMWARE, OFLOG_KIND::SYS_STATS, &sys, sizeof(sys));
}

void OFLOG_WRITER::writeHostStats(const OFLOG_HOST_STATS_PAYLOAD& stats) {
    writeRecord(OFLOG_SOURCE::HOST_ENGINE, OFLOG_KIND::HOST_STATS, &stats, sizeof(stats));
}

void OFLOG_WRITER::writeLatencySample(const OFLOG_LATENCY_SAMPLE_PAYLOAD& sample) {
    writeRecord(OFLOG_SOURCE::HOST_ENGINE, OFLOG_KIND::LATENCY_SAMPLE, &sample, sizeof(sample));
}

void OFLOG_WRITER::writeWifiList(const char* csv, uint16_t len) {
    writeRecord(OFLOG_SOURCE::ESP32_FIRMWARE, OFLOG_KIND::WIFI_LIST, csv, len);
}
