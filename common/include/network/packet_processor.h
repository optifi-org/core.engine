/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>

class PACKET_PROCESSOR {
public:
    PACKET_PROCESSOR() = default;

    bool isIpv4(const uint8_t* packet, uint32_t size) const;
    bool isIcmpEchoRequest(const uint8_t* packet, uint32_t size) const;
    bool createIcmpReply(const uint8_t* requestPacket,
                         uint32_t size,
                         uint8_t* outReplyBuf,
                         uint32_t outCap,
                         uint32_t* outSize) const;

private:
    uint16_t calculateChecksum(const uint8_t* data, size_t length) const;
};
