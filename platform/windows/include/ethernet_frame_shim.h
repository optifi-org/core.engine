/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstdint>

class ETHERNET_FRAME_SHIM {
public:
    static bool wrapIpPacket(const uint8_t* ipPacket,
                             uint32_t ipSize,
                             uint8_t* outEthFrame,
                             uint32_t outCap,
                             uint32_t* outEthSize);

    static void unwrapEthernetFrame(const uint8_t* frameData,
                                    uint32_t frameSize,
                                    const uint8_t** outPayload,
                                    uint32_t* outPayloadSize);
};
