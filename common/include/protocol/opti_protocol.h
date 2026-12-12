/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include "config/engine_constants.h"

enum class PACKET_TYPE : uint8_t {
    DATA = OPTIFI_PKT_DATA,
    CONTROL = OPTIFI_PKT_CONTROL,
    STATUS = OPTIFI_PKT_STATUS,
    CREDIT = OPTIFI_PKT_CREDIT,
    LOG_BIN = OPTIFI_PKT_LOG_BIN,
    WIFI_BIN = OPTIFI_PKT_WIFI_BIN,
    SYS_BIN = OPTIFI_PKT_SYS_BIN,
    WIFI_CFG = OPTIFI_PKT_WIFI_CFG,
    SCAN_BIN = OPTIFI_PKT_SCAN_BIN
};

#pragma pack(push, 1)
struct OPTIFI_BIN_LOG_RECORD {
    uint32_t tsMs;
    uint16_t eventId;
    uint8_t level;
    uint8_t tagId;
    int32_t args[3];
};

struct OPTIFI_BIN_WIFI_STATUS {
    uint8_t connected;
    int8_t rssi;
    int16_t lastReason;
    uint8_t ip[4];
    uint32_t fwRx;
    uint32_t fwTx;
    char ssid[33];
    uint8_t reserved[3];
};

struct OPTIFI_BIN_SYS_STATS {
    uint32_t intFree;
    uint32_t intTotal;
    uint32_t intMinFree;
    uint32_t intLargestBlk;
    uint32_t dmaFree;
    uint32_t psramFree;
    uint32_t psramTotal;
    uint32_t psramMinFree;
    uint32_t appBytes;
    uint32_t partBytes;
    uint32_t flashBytes;
    uint32_t uptimeMs;
    uint16_t cpuMhz;
    uint16_t urxStackHwm;
    uint16_t utxStackHwm;
    uint16_t mainStackHwm;
    uint16_t usbPoolFree;
    uint16_t usbPoolTotal;
    uint16_t natActive;
    uint16_t poolDrops;
    uint8_t powerMode;
    uint8_t wifiChannel;
    uint8_t credSource;
    uint8_t reserved;
};

struct OPTIFI_BIN_WIFI_CFG {
    char ssid[33];
    char password[65];
    uint8_t saveNvs;
    uint8_t reserved[3];
};

struct OPTIFI_BIN_SCAN_ENTRY {
    int8_t rssi;
    uint8_t channel;
    uint8_t authmode;
    uint8_t ssidLen;
    char ssid[33];
};
#pragma pack(pop)

static_assert(sizeof(OPTIFI_BIN_LOG_RECORD) == 20, "OPTIFI_BIN_LOG_RECORD must be 20 bytes");
static_assert(sizeof(OPTIFI_BIN_WIFI_STATUS) == 52, "OPTIFI_BIN_WIFI_STATUS must be 52 bytes");
static_assert(sizeof(OPTIFI_BIN_SYS_STATS) == 68, "OPTIFI_BIN_SYS_STATS must be 68 bytes");
static_assert(sizeof(OPTIFI_BIN_WIFI_CFG) == 102, "OPTIFI_BIN_WIFI_CFG must be 102 bytes");
static_assert(sizeof(OPTIFI_BIN_SCAN_ENTRY) == 37, "OPTIFI_BIN_SCAN_ENTRY must be 37 bytes");

enum class CONTROL_OPCODE : uint8_t {
    SCAN_WIFI = OPTIFI_CTRL_SCAN,
    SET_MODE = OPTIFI_CTRL_SET_MODE,
    FORGET_WIFI = OPTIFI_CTRL_FORGET_WIFI
};

enum class RX_STATE : uint8_t {
    M0 = 0,
    M1,
    M2,
    M3,
    TYPE,
    LEN_LO,
    LEN_HI,
    PAYLOAD
};

struct DECODED_FRAME {
    PACKET_TYPE type;
    const uint8_t* payload;
    uint16_t length;
};

using FRAME_CALLBACK_FN = void (*)(const DECODED_FRAME* frame, void* userData);

class OPTI_FRAME_CODEC {
public:
    OPTI_FRAME_CODEC() = default;

    size_t encodePacket(PACKET_TYPE type,
                        const uint8_t* payload,
                        uint16_t length,
                        uint8_t* outBuf,
                        size_t outCapacity) const;

    size_t encodeDataFrame(const uint8_t* payload,
                           uint16_t length,
                           uint8_t* outBuf,
                           size_t outCapacity) const;

    size_t encodeControlFrame(CONTROL_OPCODE opcode,
                              uint8_t value,
                              uint8_t* outBuf,
                              size_t outCapacity) const;

    void feedBytes(const uint8_t* data,
                   size_t length,
                   FRAME_CALLBACK_FN callback,
                   void* userData);

    void reset();

private:
    RX_STATE m_rxState = RX_STATE::M0;
    uint8_t m_pendingType = 0;
    uint16_t m_expectedRxLen = 0;
    uint16_t m_currentRxLen = 0;
    uint8_t m_reassemblyBuffer[OPTIFI_MAX_PAYLOAD_SIZE]{};
};
