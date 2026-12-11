/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "network/packet_processor.h"
#include <cstring>

static constexpr uint32_t MIN_IPV4_HEADER_LEN = 20;
static constexpr uint32_t MIN_ICMP_PACKET_LEN = 34;
static constexpr uint8_t IPV4_VERSION = 4;
static constexpr uint8_t IPV4_PROTO_ICMP = 0x01;
static constexpr uint8_t ICMP_ECHO_REQUEST_TYPE = 0x08;
static constexpr uint8_t ICMP_ECHO_REPLY_TYPE = 0x00;

bool PACKET_PROCESSOR::isIpv4(const uint8_t* packet, uint32_t size) const {
    if (!packet || size < MIN_IPV4_HEADER_LEN) {
        return false;
    }
    return (packet[0] >> 4) == IPV4_VERSION;
}

bool PACKET_PROCESSOR::isIcmpEchoRequest(const uint8_t* packet, uint32_t size) const {
    if (!packet || size < MIN_ICMP_PACKET_LEN) {
        return false;
    }
    if (!isIpv4(packet, size)) {
        return false;
    }
    if (packet[9] != IPV4_PROTO_ICMP) {
        return false;
    }

    const int ipHeaderLen = (packet[0] & 0x0F) * 4;
    if (ipHeaderLen < static_cast<int>(MIN_IPV4_HEADER_LEN) ||
        size < static_cast<uint32_t>(ipHeaderLen + 8)) {
        return false;
    }
    return packet[ipHeaderLen] == ICMP_ECHO_REQUEST_TYPE;
}

bool PACKET_PROCESSOR::createIcmpReply(const uint8_t* requestPacket,
                                       uint32_t size,
                                       uint8_t* outReplyBuf,
                                       uint32_t outCap,
                                       uint32_t* outSize) const {
    if (!requestPacket || !outReplyBuf || !outSize || size > outCap || size < MIN_IPV4_HEADER_LEN) {
        return false;
    }

    std::memcpy(outReplyBuf, requestPacket, size);
    for (int i = 0; i < 4; i++) {
        const uint8_t tmp = outReplyBuf[12 + i];
        outReplyBuf[12 + i] = outReplyBuf[16 + i];
        outReplyBuf[16 + i] = tmp;
    }

    const int ipHeaderLen = (requestPacket[0] & 0x0F) * 4;
    if (ipHeaderLen < static_cast<int>(MIN_IPV4_HEADER_LEN) ||
        size < static_cast<uint32_t>(ipHeaderLen + 4)) {
        return false;
    }

    const int icmpOffset = ipHeaderLen;
    outReplyBuf[icmpOffset] = ICMP_ECHO_REPLY_TYPE;
    outReplyBuf[icmpOffset + 2] = 0x00;
    outReplyBuf[icmpOffset + 3] = 0x00;

    const uint16_t checksum = calculateChecksum(&outReplyBuf[icmpOffset], size - icmpOffset);
    outReplyBuf[icmpOffset + 2] = static_cast<uint8_t>((checksum >> 8) & 0xFFU);
    outReplyBuf[icmpOffset + 3] = static_cast<uint8_t>(checksum & 0xFFU);
    *outSize = size;
    return true;
}

uint16_t PACKET_PROCESSOR::calculateChecksum(const uint8_t* data, size_t length) const {
    uint32_t sum = 0;
    for (size_t i = 0; i < length; i += 2) {
        const uint16_t word = static_cast<uint16_t>(
            (static_cast<uint16_t>(data[i]) << 8) + (i + 1 < length ? data[i + 1] : 0));
        sum += word;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    return static_cast<uint16_t>(~sum);
}
