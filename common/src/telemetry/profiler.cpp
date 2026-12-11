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
