/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstdio>
#include <cstdint>

#define OPTIFI_UNUSED(x) ((void)(x))
#define OPTIFI_ARRAY_LEN(arr) (sizeof(arr) / sizeof((arr)[0]))

#define OPTIFI_PACK_U16_LE(buf, val)                                           \
    do {                                                                       \
        (buf)[0] = static_cast<uint8_t>((val) & 0xFFU);                        \
        (buf)[1] = static_cast<uint8_t>(((val) >> 8) & 0xFFU);                 \
    } while (0)

#define OPTIFI_READ_U16_LE(buf)                                                \
    static_cast<uint16_t>(static_cast<uint16_t>((buf)[0]) |                    \
                          (static_cast<uint16_t>((buf)[1]) << 8))

#define OPTIFI_READ_U32_LE(buf)                                                \
    (static_cast<uint32_t>((buf)[0]) |                                         \
     (static_cast<uint32_t>((buf)[1]) << 8) |                                  \
     (static_cast<uint32_t>((buf)[2]) << 16) |                                 \
     (static_cast<uint32_t>((buf)[3]) << 24))

#define OPTIFI_WRITE_U16_BE(buf, val)                                          \
    do {                                                                       \
        (buf)[0] = static_cast<uint8_t>(((val) >> 8) & 0xFFU);                 \
        (buf)[1] = static_cast<uint8_t>((val) & 0xFFU);                        \
    } while (0)

#define OPTIFI_READ_U16_BE(buf)                                                \
    static_cast<uint16_t>((static_cast<uint16_t>((buf)[0]) << 8) |             \
                          static_cast<uint16_t>((buf)[1]))

#define OPTIFI_LOG_INFO(tag, fmt, ...)                                         \
    std::printf("[%s] " fmt "\n", (tag), ##__VA_ARGS__)

#define OPTIFI_LOG_ERR(tag, fmt, ...)                                          \
    std::fprintf(stderr, "[%s] " fmt "\n", (tag), ##__VA_ARGS__)

#define OPTIFI_NON_COPYABLE(ClassName)                                         \
    ClassName(const ClassName&) = delete;                                      \
    ClassName& operator=(const ClassName&) = delete
