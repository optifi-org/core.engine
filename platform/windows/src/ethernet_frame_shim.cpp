/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "ethernet_frame_shim.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"
#include <cstring>

static constexpr uint8_t IP_VERSION_4 = 4;
static constexpr uint8_t IP_VERSION_6 = 6;

bool ETHERNET_FRAME_SHIM::wrapIpPacket(const uint8_t* ipPacket,
                                       uint32_t ipSize,
                                       uint8_t* outEthFrame,
                                       uint32_t outCap,
                                       uint32_t* outEthSize) {
    if (!ipPacket || ipSize == 0 || !outEthFrame || !outEthSize) {
        return false;
    }
    if (ipSize + OPTIFI_MIN_ETH_FRAME_SIZE > outCap) {
        return false;
    }

    const uint8_t version = static_cast<uint8_t>(ipPacket[0] >> 4);
    uint16_t ethType = 0;
    if (version == IP_VERSION_4) {
        ethType = OPTIFI_ETH_TYPE_IPV4;
    } else if (version == IP_VERSION_6) {
        ethType = OPTIFI_ETH_TYPE_IPV6;
    } else {
        return false;
    }

    std::memcpy(outEthFrame, OPTIFI_USB_MAC, OPTIFI_MAC_ADDR_LEN);
    std::memcpy(outEthFrame + OPTIFI_MAC_ADDR_LEN, OPTIFI_HOST_MAC, OPTIFI_MAC_ADDR_LEN);
    OPTIFI_WRITE_U16_BE(outEthFrame + 12, ethType);
    std::memcpy(outEthFrame + OPTIFI_MIN_ETH_FRAME_SIZE, ipPacket, ipSize);

    *outEthSize = ipSize + static_cast<uint32_t>(OPTIFI_MIN_ETH_FRAME_SIZE);
    return true;
}

void ETHERNET_FRAME_SHIM::unwrapEthernetFrame(const uint8_t* frameData,
                                              uint32_t frameSize,
                                              const uint8_t** outPayload,
                                              uint32_t* outPayloadSize) {
    if (!frameData || !outPayload || !outPayloadSize) {
        return;
    }

    const uint8_t* payload = frameData;
    uint32_t payloadSize = frameSize;

    if (frameSize >= OPTIFI_MIN_ETH_FRAME_SIZE) {
        const uint16_t ethType = OPTIFI_READ_U16_BE(frameData + 12);
        if (ethType == OPTIFI_ETH_TYPE_IPV4 || ethType == OPTIFI_ETH_TYPE_IPV6) {
            payload = frameData + OPTIFI_MIN_ETH_FRAME_SIZE;
            payloadSize = frameSize - static_cast<uint32_t>(OPTIFI_MIN_ETH_FRAME_SIZE);
        }
    }

    *outPayload = payload;
    *outPayloadSize = payloadSize;
}
