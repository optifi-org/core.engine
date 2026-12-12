/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct ESP_ROM_RESPONSE {
    uint8_t op = 0;
    uint16_t size = 0;
    uint32_t value = 0;
    uint8_t status = 0;
    uint8_t error = 0;
    bool ok = false;
    std::vector<uint8_t> body;
};

struct SERIAL_PORT_CANDIDATE {
    std::string port;
    std::string deviceName;
    int score = 0;
};

struct ESP_FLASH_OPTIONS {
    std::string port;
    std::string binPath;
    uint32_t offset = 0x0;
    uint32_t baud = 460800;
    bool noReset = false;
    bool verifySyncOnly = false;
};

class ESP_ROM_FLASHER {
public:
    static constexpr uint8_t SLIP_END = 0xC0;
    static constexpr uint8_t SLIP_ESC = 0xDB;
    static constexpr uint8_t SLIP_ESC_END = 0xDC;
    static constexpr uint8_t SLIP_ESC_ESC = 0xDD;

    static constexpr uint8_t CMD_FLASH_BEGIN = 0x02;
    static constexpr uint8_t CMD_FLASH_DATA = 0x03;
    static constexpr uint8_t CMD_FLASH_END = 0x04;
    static constexpr uint8_t CMD_SYNC = 0x08;
    static constexpr uint8_t CMD_SPI_SET_PARAMS = 0x0B;
    static constexpr uint8_t CMD_SPI_ATTACH = 0x0D;
    static constexpr uint8_t CMD_CHANGE_BAUDRATE = 0x0F;

    static constexpr uint8_t CHECKSUM_MAGIC = 0xEF;
    static constexpr uint32_t FLASH_WRITE_SIZE = 1024;
    static constexpr uint32_t INITIAL_BAUD = 115200;
    static constexpr uint32_t DEFAULT_FAST_BAUD = 460800;
    static constexpr uint32_t DEFAULT_SPI_FLASH_BYTES = 8U * 1024U * 1024U;

    // Pure protocol codec helpers (deterministic and unit-tested without hardware)
    static uint32_t computeChecksum(const uint8_t* data, size_t len);
    static std::vector<uint8_t> slipEncode(const uint8_t* raw, size_t len);
    static std::vector<uint8_t> buildCommandFrame(uint8_t op,
                                                  const uint8_t* payload,
                                                  size_t payloadLen,
                                                  uint32_t checksum);
    static bool parseResponseFrame(const uint8_t* raw, size_t rawLen, ESP_ROM_RESPONSE* outResp);
    static std::vector<uint8_t> buildSyncPayload();
    static std::vector<uint8_t> buildSpiAttachPayload();
    static std::vector<uint8_t> buildSpiSetParamsPayload(uint32_t totalFlashBytes);
    static std::vector<uint8_t> buildChangeBaudPayload(uint32_t newBaud, uint32_t oldBaud = 0);
    static std::vector<uint8_t> buildFlashBeginPayload(uint32_t eraseSize,
                                                       uint32_t numBlocks,
                                                       uint32_t blockSize,
                                                       uint32_t offset);
    static std::vector<uint8_t> buildFlashDataPayload(const uint8_t* block,
                                                      size_t len,
                                                      uint32_t seq);
    static std::vector<uint8_t> buildFlashEndPayload(bool reboot);

    // Host serial port discovery & standalone flashing
    static int scoreSerialDeviceName(const std::string& deviceName);
    static std::vector<SERIAL_PORT_CANDIDATE> rankSerialCandidates(const std::vector<SERIAL_PORT_CANDIDATE>& raw);
    static std::vector<SERIAL_PORT_CANDIDATE> detectCandidatePorts();
    static std::string detectDefaultPort();
    static bool flashMergedBinary(const ESP_FLASH_OPTIONS& opts, std::string* outError = nullptr);
};
