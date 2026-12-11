/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "network/packet_processor.h"
#include "config/engine_constants.h"
#include <cstring>

static constexpr uint32_t MIN_IPV4_HEADER_LEN = 20;
static constexpr uint32_t MIN_ICMP_PACKET_LEN = 34;
static constexpr uint8_t IPV4_VERSION = 4;
static constexpr uint8_t IPV4_PROTO_ICMP = 0x01;
static constexpr uint8_t IPV4_PROTO_TCP = 0x06;
static constexpr uint8_t IPV4_PROTO_UDP = 0x11;
static constexpr uint8_t ICMP_ECHO_REQUEST_TYPE = 0x08;
static constexpr uint8_t ICMP_ECHO_REPLY_TYPE = 0x00;
static constexpr uint16_t DNS_PORT = 53;

const char* PACKET_PROCESSOR::protoName(PACKET_PROTO proto) {
    switch (proto) {
    case PACKET_PROTO::ARP:  return "ARP";
    case PACKET_PROTO::IPV4: return "IPV4";
    case PACKET_PROTO::ICMP: return "ICMP";
    case PACKET_PROTO::TCP:  return "TCP";
    case PACKET_PROTO::UDP:  return "UDP";
    case PACKET_PROTO::DNS:  return "DNS";
    case PACKET_PROTO::IPV6: return "IPV6";
    default:                 return "OTHER";
    }
}

PACKET_SUMMARY PACKET_PROCESSOR::classifyEthernetFrame(const uint8_t* frame, uint32_t size) const {
    PACKET_SUMMARY summary{};
    if (!frame || size < OPTIFI_MIN_ETH_FRAME_SIZE) {
        return summary;
    }

    const uint16_t etherType = static_cast<uint16_t>(
        (static_cast<uint16_t>(frame[12]) << 8) | frame[13]);

    if (etherType == OPTIFI_ETH_TYPE_ARP) {
        summary.proto = PACKET_PROTO::ARP;
        return summary;
    }
    if (etherType == OPTIFI_ETH_TYPE_IPV6) {
        summary.proto = PACKET_PROTO::IPV6;
        return summary;
    }
    if (etherType != OPTIFI_ETH_TYPE_IPV4 || size < OPTIFI_MIN_ETH_FRAME_SIZE + MIN_IPV4_HEADER_LEN) {
        return summary;
    }

    const uint8_t* ip = frame + OPTIFI_MIN_ETH_FRAME_SIZE;
    const uint32_t ipAvail = size - OPTIFI_MIN_ETH_FRAME_SIZE;
    if ((ip[0] >> 4) != IPV4_VERSION) {
        return summary;
    }

    const uint32_t ihl = static_cast<uint32_t>(ip[0] & 0x0FU) * 4U;
    if (ihl < MIN_IPV4_HEADER_LEN || ipAvail < ihl) {
        summary.proto = PACKET_PROTO::IPV4;
        return summary;
    }

    const uint8_t ipProto = ip[9];
    if (ipProto == IPV4_PROTO_ICMP) {
        summary.proto = PACKET_PROTO::ICMP;
        return summary;
    }

    if ((ipProto == IPV4_PROTO_TCP || ipProto == IPV4_PROTO_UDP) && ipAvail >= ihl + 4U) {
        const uint8_t* l4 = ip + ihl;
        summary.srcPort = static_cast<uint16_t>((static_cast<uint16_t>(l4[0]) << 8) | l4[1]);
        summary.dstPort = static_cast<uint16_t>((static_cast<uint16_t>(l4[2]) << 8) | l4[3]);
        if (summary.srcPort == DNS_PORT || summary.dstPort == DNS_PORT) {
            summary.proto = PACKET_PROTO::DNS;
        } else {
            summary.proto = (ipProto == IPV4_PROTO_TCP) ? PACKET_PROTO::TCP : PACKET_PROTO::UDP;
        }
        return summary;
    }

    summary.proto = PACKET_PROTO::IPV4;
    return summary;
}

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
