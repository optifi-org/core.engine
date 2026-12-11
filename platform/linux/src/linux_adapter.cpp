/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "linux_adapter.h"
#include "config/engine_constants.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/if_tun.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

static constexpr char TUN_DEVICE_PATH[] = "/dev/net/tun";
static constexpr size_t NET_CMD_BUF_SIZE = 256;
static constexpr int TAP_POLL_TIMEOUT_MS = 1;
static constexpr int DEFAULT_ROUTE_METRIC = 100;

LINUX_ADAPTER::LINUX_ADAPTER(const char* name) {
    if (name) {
        std::strncpy(m_name, name, sizeof(m_name) - 1);
        m_name[sizeof(m_name) - 1] = '\0';
    }
}

LINUX_ADAPTER::~LINUX_ADAPTER() {
    shutdown();
}

bool LINUX_ADAPTER::initialize() {
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Opening TAP device...");
    m_fd = open(TUN_DEVICE_PATH, O_RDWR);
    if (m_fd < 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER, "FAILED to open %s. Are you root?", TUN_DEVICE_PATH);
        return false;
    }

    struct ifreq ifr;
    std::memset(&ifr, 0, sizeof(ifr));
    // Use IFF_TAP for Ethernet framing
    ifr.ifr_flags = IFF_TAP | IFF_NO_PI;
    std::strncpy(ifr.ifr_name, m_name, IFNAMSIZ - 1);

    if (ioctl(m_fd, TUNSETIFF, static_cast<void*>(&ifr)) < 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER, "ioctl(TUNSETIFF) failed for %s", m_name);
        close(m_fd);
        m_fd = -1;
        return false;
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER,
                    "Configuring %s (UP, MTU=%d, IP=%s)...",
                    m_name,
                    OPTIFI_ADAPTER_MTU,
                    OPTIFI_STATIC_IP);
    configureInterface();
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Ethernet Bridge (TAP) Mode Ready.");
    return true;
}

bool LINUX_ADAPTER::startSession(uint32_t bufferSize) {
    if (bufferSize == 0) {
        return false;
    }
    m_buffer = std::make_unique<uint8_t[]>(bufferSize);
    m_bufferSize = bufferSize;
    return true;
}

void LINUX_ADAPTER::shutdown() {
    if (m_fd >= 0) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Closing TUN device.");
        close(m_fd);
        m_fd = -1;
    }
}

uint8_t* LINUX_ADAPTER::readPacket(uint32_t* outPacketSize) {
    if (m_fd < 0 || !m_buffer || !outPacketSize) {
        return nullptr;
    }

    struct pollfd pfd = {m_fd, POLLIN, 0};
    if (poll(&pfd, 1, TAP_POLL_TIMEOUT_MS) > 0 && (pfd.revents & POLLIN)) {
        const ssize_t n = read(m_fd, m_buffer.get(), m_bufferSize);
        if (n > 0) {
            *outPacketSize = static_cast<uint32_t>(n);
            return m_buffer.get();
        }
    }
    return nullptr;
}

void LINUX_ADAPTER::releasePacket(const uint8_t* packet) {
    OPTIFI_UNUSED(packet);
}

bool LINUX_ADAPTER::sendPacket(const uint8_t* packet, uint32_t packetSize) {
    if (m_fd < 0 || !packet || packetSize == 0) {
        return false;
    }
    return write(m_fd, packet, packetSize) == static_cast<ssize_t>(packetSize);
}

void LINUX_ADAPTER::configureInterface() const {
    char cmdBuf[NET_CMD_BUF_SIZE];

    // 1. Clean and bring interface UP
    std::snprintf(cmdBuf, sizeof(cmdBuf), "sudo ip addr flush dev %s", m_name);
    runNetCommand(cmdBuf);

    std::snprintf(cmdBuf, sizeof(cmdBuf), "sudo ip link set %s up", m_name);
    runNetCommand(cmdBuf);

    // 2. Set MTU and MAC
    std::snprintf(cmdBuf, sizeof(cmdBuf), "sudo ip link set dev %s mtu %d", m_name, OPTIFI_ADAPTER_MTU);
    runNetCommand(cmdBuf);

    std::snprintf(cmdBuf, sizeof(cmdBuf), "sudo ip link set dev %s address %s", m_name, OPTIFI_HOST_MAC_STR);
    runNetCommand(cmdBuf);

    // 3. Set IP address with proper broadcast
    std::snprintf(cmdBuf,
                  sizeof(cmdBuf),
                  "sudo ip addr add %s/%d brd + dev %s",
                  OPTIFI_STATIC_IP,
                  OPTIFI_PREFIX_LEN,
                  m_name);
    runNetCommand(cmdBuf);

    // 4. Disable checksum offloading
    std::snprintf(cmdBuf, sizeof(cmdBuf), "sudo ethtool -K %s tx off 2>/dev/null", m_name);
    runNetCommand(cmdBuf);

    // 5. Route traffic through the ESP32 gateway
    std::snprintf(cmdBuf,
                  sizeof(cmdBuf),
                  "sudo ip route replace default via %s dev %s metric %d onlink",
                  OPTIFI_GATEWAY_IP,
                  m_name,
                  DEFAULT_ROUTE_METRIC);
    runNetCommand(cmdBuf);

    std::snprintf(cmdBuf,
                  sizeof(cmdBuf),
                  "sudo ip route replace %s via %s dev %s onlink",
                  OPTIFI_DIAG_ROUTE_IP,
                  OPTIFI_GATEWAY_IP,
                  m_name);
    runNetCommand(cmdBuf);
}

void LINUX_ADAPTER::runNetCommand(const char* cmd) {
    const int rc = std::system(cmd);
    OPTIFI_UNUSED(rc);
}
