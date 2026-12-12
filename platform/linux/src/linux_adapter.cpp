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
static constexpr char SAVED_ROUTES_BACKUP_PATH[] = "/tmp/optifi_saved_routes.bak";
static constexpr size_t NET_CMD_BUF_SIZE = 320;
static constexpr int TAP_POLL_TIMEOUT_MS = 1;
static constexpr int DEFAULT_ROUTE_METRIC = 100;

LINUX_ADAPTER::LINUX_ADAPTER(const char* name) {
    if (name) {
        std::snprintf(m_name, sizeof(m_name), "%s", name);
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
    std::snprintf(ifr.ifr_name, IFNAMSIZ, "%s", m_name);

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
    backupDefaultRoutes();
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
    if (m_networkConfigured) {
        cleanupNetworkState();
        m_networkConfigured = false;
    }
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

void LINUX_ADAPTER::formatPrivilegedCmd(char* outBuf, size_t outCap, const char* rawCmd) {
    if (!outBuf || outCap == 0 || !rawCmd) {
        return;
    }
    if (geteuid() == 0) {
        std::snprintf(outBuf, outCap, "%s", rawCmd);
    } else {
        std::snprintf(outBuf, outCap, "sudo -n %s", rawCmd);
    }
}

void LINUX_ADAPTER::backupDefaultRoutes() {
    m_savedRouteCount = 0;
    FILE* pipe = popen("ip -4 route show default 2>/dev/null", "r");
    if (!pipe) {
        return;
    }

    FILE* backupFile = std::fopen(SAVED_ROUTES_BACKUP_PATH, "w");
    char line[ROUTE_LINE_LEN];
    while (std::fgets(line, sizeof(line), pipe) != nullptr) {
        const size_t len = std::strlen(line);
        if (len > 0 && line[len - 1] == '\n') {
            line[len - 1] = '\0';
        }
        // Ignore any stale routes belonging to our own virtual interface
        char devNeedle[IFNAMSIZ + 8];
        std::snprintf(devNeedle, sizeof(devNeedle), "dev %s", m_name);
        if (line[0] == '\0' || std::strstr(line, devNeedle) != nullptr) {
            continue;
        }
        if (m_savedRouteCount < MAX_SAVED_ROUTES) {
            std::snprintf(m_savedDefaultRoutes[m_savedRouteCount], ROUTE_LINE_LEN, "%s", line);
            m_savedRouteCount++;
        }
        if (backupFile) {
            std::fprintf(backupFile, "%s\n", line);
        }
    }
    if (backupFile) {
        std::fclose(backupFile);
    }
    pclose(pipe);
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Backed up %zu existing default route(s).", m_savedRouteCount);
}

void LINUX_ADAPTER::configureInterface() {
    char rawCmd[NET_CMD_BUF_SIZE];
    char privCmd[NET_CMD_BUF_SIZE + 16];

    // 1. Remove any stale OptiFi routes from an abrupt previous exit
    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del %s dev %s 2>/dev/null || true", OPTIFI_DIAG_ROUTE_IP, m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del default dev %s 2>/dev/null || true", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    // 2. Clean and bring interface UP
    std::snprintf(rawCmd, sizeof(rawCmd), "ip addr flush dev %s", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set %s up", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    // 3. Set MTU and MAC
    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s mtu %d", m_name, OPTIFI_ADAPTER_MTU);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s address %s", m_name, OPTIFI_HOST_MAC_STR);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    // 4. Set IP address with proper broadcast
    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip addr add %s/%d brd + dev %s",
                  OPTIFI_STATIC_IP,
                  OPTIFI_PREFIX_LEN,
                  m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    // 5. Disable checksum offloading
    std::snprintf(rawCmd, sizeof(rawCmd), "ethtool -K %s tx off 2>/dev/null || true", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    // 6. Add (do NOT replace!) lower-metric default route so NetworkManager wlan0/eth0 default route stays intact
    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip route add default via %s dev %s metric %d onlink",
                  OPTIFI_GATEWAY_IP,
                  m_name,
                  DEFAULT_ROUTE_METRIC);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip route replace %s via %s dev %s onlink",
                  OPTIFI_DIAG_ROUTE_IP,
                  OPTIFI_GATEWAY_IP,
                  m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    m_networkConfigured = true;
}

void LINUX_ADAPTER::cleanupNetworkState() {
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Cleaning up routes and virtual interface %s...", m_name);
    char rawCmd[NET_CMD_BUF_SIZE];
    char privCmd[NET_CMD_BUF_SIZE + 16];

    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del %s dev %s 2>/dev/null || true", OPTIFI_DIAG_ROUTE_IP, m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del default dev %s 2>/dev/null || true", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip addr flush dev %s 2>/dev/null || true", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s down 2>/dev/null || true", m_name);
    formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
    runNetCommand(privCmd);

    // Ensure at least one non-OptiFi default route remains active; restore backed-up routes if missing
    bool hasDefaultRoute = false;
    FILE* checkPipe = popen("ip -4 route show default 2>/dev/null", "r");
    if (checkPipe) {
        char checkBuf[ROUTE_LINE_LEN];
        char devNeedle[IFNAMSIZ + 8];
        std::snprintf(devNeedle, sizeof(devNeedle), "dev %s", m_name);
        while (std::fgets(checkBuf, sizeof(checkBuf), checkPipe) != nullptr) {
            if (checkBuf[0] != '\0' && std::strstr(checkBuf, devNeedle) == nullptr) {
                hasDefaultRoute = true;
                break;
            }
        }
        pclose(checkPipe);
    }

    if (!hasDefaultRoute && m_savedRouteCount > 0) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Restoring pre-existing host default route(s)...");
        for (size_t i = 0; i < m_savedRouteCount; i++) {
            std::snprintf(rawCmd, sizeof(rawCmd), "ip route replace %s 2>/dev/null || true", m_savedDefaultRoutes[i]);
            formatPrivilegedCmd(privCmd, sizeof(privCmd), rawCmd);
            runNetCommand(privCmd);
        }
    }

    std::remove(SAVED_ROUTES_BACKUP_PATH);
}

void LINUX_ADAPTER::runNetCommand(const char* cmd) {
    const int rc = std::system(cmd);
    OPTIFI_UNUSED(rc);
}
