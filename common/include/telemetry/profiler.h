/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

struct PACKET_METRICS {
    uint64_t processingTimeMicroseconds;
    size_t bytesTransferred;
};

class PROFILER {
public:
    PROFILER() = default;

    void startPacketTrace();
    void endPacketTrace(size_t packetSizeBytes);
    PACKET_METRICS getLastPacketMetrics() const;

private:
    std::chrono::time_point<std::chrono::high_resolution_clock> m_startTime;
    PACKET_METRICS m_lastMetrics = {0, 0};
};
