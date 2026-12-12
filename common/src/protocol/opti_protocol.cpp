/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "protocol/opti_protocol.h"
#include "config/optifi_macros.h"
#include <cstring>

size_t OPTI_FRAME_CODEC::encodePacket(PACKET_TYPE type,
                                       const uint8_t* payload,
                                       uint16_t length,
                                       uint8_t* outBuf,
                                       size_t outCapacity) const {
    if (!payload || !outBuf || (OPTIFI_HEADER_SIZE + length > outCapacity)) {
        return 0;
    }

    outBuf[0] = OPTIFI_MAGIC_B0;
    outBuf[1] = OPTIFI_MAGIC_B1;
    outBuf[2] = OPTIFI_MAGIC_B2;
    outBuf[3] = OPTIFI_MAGIC_B3;
    outBuf[4] = static_cast<uint8_t>(type);
    OPTIFI_PACK_U16_LE(&outBuf[5], length);
    std::memcpy(&outBuf[OPTIFI_HEADER_SIZE], payload, length);

    return OPTIFI_HEADER_SIZE + length;
}

size_t OPTI_FRAME_CODEC::encodeDataFrame(const uint8_t* payload,
                                         uint16_t length,
                                         uint8_t* outBuf,
                                         size_t outCapacity) const {
    return encodePacket(PACKET_TYPE::DATA, payload, length, outBuf, outCapacity);
}

size_t OPTI_FRAME_CODEC::encodeControlFrame(CONTROL_OPCODE opcode,
                                            uint8_t value,
                                            uint8_t* outBuf,
                                            size_t outCapacity) const {
    if (!outBuf || outCapacity < OPTIFI_HEADER_SIZE) {
        return 0;
    }

    outBuf[0] = OPTIFI_MAGIC_B0;
    outBuf[1] = OPTIFI_MAGIC_B1;
    outBuf[2] = OPTIFI_MAGIC_B2;
    outBuf[3] = OPTIFI_MAGIC_B3;
    outBuf[4] = static_cast<uint8_t>(PACKET_TYPE::CONTROL);
    outBuf[5] = static_cast<uint8_t>(opcode);
    outBuf[6] = value;

    return OPTIFI_HEADER_SIZE;
}

void OPTI_FRAME_CODEC::feedBytes(const uint8_t* data,
                                 size_t length,
                                 FRAME_CALLBACK_FN callback,
                                 void* userData) {
    if (!data || length == 0) {
        return;
    }

    const uint8_t* ptr = data;
    size_t remaining = length;

    while (remaining > 0) {
        switch (m_rxState) {
        case RX_STATE::M0:
            if (*ptr == OPTIFI_MAGIC_B0) {
                m_rxState = RX_STATE::M1;
            }
            ptr++;
            remaining--;
            break;

        case RX_STATE::M1:
            if (*ptr == OPTIFI_MAGIC_B1) {
                m_rxState = RX_STATE::M2;
            } else if (*ptr != OPTIFI_MAGIC_B0) {
                m_rxState = RX_STATE::M0;
            }
            ptr++;
            remaining--;
            break;

        case RX_STATE::M2:
            if (*ptr == OPTIFI_MAGIC_B2) {
                m_rxState = RX_STATE::M3;
            } else if (*ptr == OPTIFI_MAGIC_B0) {
                m_rxState = RX_STATE::M1;
            } else {
                m_rxState = RX_STATE::M0;
            }
            ptr++;
            remaining--;
            break;

        case RX_STATE::M3:
            if (*ptr == OPTIFI_MAGIC_B3) {
                m_rxState = RX_STATE::TYPE;
            } else if (*ptr == OPTIFI_MAGIC_B0) {
                m_rxState = RX_STATE::M1;
            } else {
                m_rxState = RX_STATE::M0;
            }
            ptr++;
            remaining--;
            break;

        case RX_STATE::TYPE:
            m_pendingType = *ptr;
            m_rxState = RX_STATE::LEN_LO;
            ptr++;
            remaining--;
            break;

        case RX_STATE::LEN_LO:
            m_expectedRxLen = *ptr;
            m_rxState = RX_STATE::LEN_HI;
            ptr++;
            remaining--;
            break;

        case RX_STATE::LEN_HI:
            m_expectedRxLen |= static_cast<uint16_t>(*ptr) << 8;
            ptr++;
            remaining--;
            if (m_expectedRxLen == 0 || m_expectedRxLen > OPTIFI_MAX_PAYLOAD_SIZE) {
                OPTIFI_LOG_ERR(OPTIFI_TAG_USB_TO_TAP, "Dropping invalid frame length: %u", m_expectedRxLen);
                reset();
            } else {
                m_rxState = RX_STATE::PAYLOAD;
            }
            break;

        case RX_STATE::PAYLOAD: {
            const size_t needed = m_expectedRxLen - m_currentRxLen;
            const size_t toCopy = (remaining > needed) ? needed : remaining;
            std::memcpy(&m_reassemblyBuffer[m_currentRxLen], ptr, toCopy);
            m_currentRxLen += static_cast<uint16_t>(toCopy);
            ptr += toCopy;
            remaining -= toCopy;

            if (m_currentRxLen >= m_expectedRxLen) {
                if (callback) {
                    DECODED_FRAME frame;
                    frame.type = static_cast<PACKET_TYPE>(m_pendingType);
                    frame.payload = m_reassemblyBuffer;
                    frame.length = m_expectedRxLen;
                    callback(&frame, userData);
                }
                reset();
            }
            break;
        }
        }
    }
}

void OPTI_FRAME_CODEC::reset() {
    m_rxState = RX_STATE::M0;
    m_pendingType = 0;
    m_expectedRxLen = 0;
    m_currentRxLen = 0;
}
