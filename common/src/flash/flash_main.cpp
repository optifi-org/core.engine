/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "flash/esp_rom_flasher.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

static void printUsage(const char* argv0) {
    std::printf(
        "OptiFi Standalone ESP32-S3 ROM Flasher (Zero Python / ESP-IDF)\n"
        "Usage: %s --bin <merged.bin> [--port <COMx|/dev/ttyUSB0|auto>] [--baud 460800] [--offset 0x0] [--no-reset]\n"
        "       %s --detect-port | --list-ports\n",
        argv0,
        argv0);
}

int main(int argc, char** argv) {
    ESP_FLASH_OPTIONS opts;
    bool detectOnly = false;
    bool listOnly = false;

    for (int i = 1; i < argc; i++) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0) {
            printUsage(argv[0]);
            return 0;
        }
        if (std::strcmp(arg, "--detect-port") == 0) {
            detectOnly = true;
            continue;
        }
        if (std::strcmp(arg, "--list-ports") == 0) {
            listOnly = true;
            continue;
        }
        if (std::strcmp(arg, "--no-reset") == 0) {
            opts.noReset = true;
            continue;
        }
        if (std::strcmp(arg, "--sync-only") == 0) {
            opts.verifySyncOnly = true;
            continue;
        }
        if (std::strcmp(arg, "--port") == 0 && (i + 1) < argc) {
            opts.port = argv[++i];
            continue;
        }
        if ((std::strcmp(arg, "--bin") == 0 || std::strcmp(arg, "-b") == 0) && (i + 1) < argc) {
            opts.binPath = argv[++i];
            continue;
        }
        if (std::strcmp(arg, "--baud") == 0 && (i + 1) < argc) {
            opts.baud = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 0));
            continue;
        }
        if (std::strcmp(arg, "--offset") == 0 && (i + 1) < argc) {
            opts.offset = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 0));
            continue;
        }
        if (arg[0] != '-' && opts.binPath.empty()) {
            opts.binPath = arg;
            continue;
        }
        std::fprintf(stderr, "Unknown argument: %s\n", arg);
        printUsage(argv[0]);
        return 2;
    }

    if (listOnly) {
        const auto ports = ESP_ROM_FLASHER::detectCandidatePorts();
        if (ports.empty()) {
            std::printf("No candidate serial ports found.\n");
            return 1;
        }
        for (const auto& c : ports) {
            std::printf("%s\t%s\tscore=%d\n", c.port.c_str(), c.deviceName.c_str(), c.score);
        }
        return 0;
    }

    if (detectOnly) {
        const std::string port = ESP_ROM_FLASHER::detectDefaultPort();
        if (port.empty()) {
            return 1;
        }
        std::printf("%s\n", port.c_str());
        return 0;
    }

    return ESP_ROM_FLASHER::flashMergedBinary(opts) ? 0 : 1;
}
