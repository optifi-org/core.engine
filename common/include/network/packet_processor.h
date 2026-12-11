/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>

enum class PACKET_PROTO : uint8_t {
    OTHER = 0,
    ARP,
    IPV4,
    ICMP,
    TCP,
    UDP,
    DNS,
    IPV6
};

struct PACKET_SUMMARY {
    PACKET_PROTO proto = PACKET_PROTO::OTHER;
    uint16_t srcPort = 0;
    uint16_t dstPort = 0;
};

class PACKET_PROCESSOR {
public:
    PACKET_PROCESSOR() = default;

    PACKET_SUMMARY classifyEthernetFrame(const uint8_t* frame, uint32_t size) const;
    static const char* protoName(PACKET_PROTO proto);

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
