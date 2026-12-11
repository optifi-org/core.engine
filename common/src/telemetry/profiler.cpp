/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "telemetry/profiler.h"

void PROFILER::startPacketTrace() {
    m_startTime = std::chrono::high_resolution_clock::now();
}

void PROFILER::endPacketTrace(size_t packetSizeBytes) {
    const auto endTime = std::chrono::high_resolution_clock::now();
    const auto duration =
        std::chrono::duration_cast<std::chrono::microseconds>(endTime - m_startTime);
    m_lastMetrics.processingTimeMicroseconds = static_cast<uint64_t>(duration.count());
    m_lastMetrics.bytesTransferred = packetSizeBytes;
}

PACKET_METRICS PROFILER::getLastPacketMetrics() const {
    return m_lastMetrics;
}
