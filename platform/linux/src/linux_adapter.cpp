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
#include <sys/stat.h>
#include <unistd.h>

static constexpr char TUN_DEVICE_PATH[] = "/dev/net/tun";
static constexpr char SAVED_ROUTES_BACKUP_PATH[] = "/tmp/optifi_saved_routes.bak";
static constexpr char SAVED_RESOLV_BACKUP_PATH[] = "/tmp/optifi_resolv.bak";
static constexpr size_t NET_CMD_BUF_SIZE = 512;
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
    if (m_fd >= 0) {
        OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Closing TUN device.");
        close(m_fd);
        m_fd = -1;
    }
    if (m_networkConfigured) {
        cleanupNetworkState();
        m_networkConfigured = false;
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
    auto execPriv = [&](const char* cmd) {
        formatPrivilegedCmd(privCmd, sizeof(privCmd), cmd);
        runNetCommand(privCmd);
    };

    // 1. Remove any stale OptiFi routes from an abrupt previous exit
    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del %s dev %s 2>/dev/null || true", OPTIFI_DIAG_ROUTE_IP, m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del default dev %s 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    // 2. Clean and bring interface UP
    std::snprintf(rawCmd, sizeof(rawCmd), "ip addr flush dev %s", m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set %s up", m_name);
    execPriv(rawCmd);

    // 3. Set MTU, MAC, IPv4-only sysctl on TAP, and anti-bufferbloat queue depth
    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s mtu %d", m_name, OPTIFI_ADAPTER_MTU);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s address %s", m_name, OPTIFI_HOST_MAC_STR);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s txqueuelen %d 2>/dev/null || true", m_name, OPTIFI_TAP_TXQUEUELEN);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "sysctl -w net.ipv6.conf.%s.disable_ipv6=1 >/dev/null 2>&1 || true", m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "tc qdisc replace dev %s root fq_codel 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    // 4. Set IP address with proper broadcast and static permanent ARP neighbor for ESP32 gateway
    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip addr add %s/%d brd + dev %s",
                  OPTIFI_STATIC_IP,
                  OPTIFI_PREFIX_LEN,
                  m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip neigh replace %s lladdr %s dev %s nud permanent 2>/dev/null || true",
                  OPTIFI_GATEWAY_IP,
                  OPTIFI_USB_MAC_STR,
                  m_name);
    execPriv(rawCmd);

    // 5. Disable checksum offloading
    std::snprintf(rawCmd, sizeof(rawCmd), "ethtool -K %s tx off 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    // 6. Add (do NOT replace!) lower-metric default route so NetworkManager wlan0/eth0 default route stays intact
    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip route add default via %s dev %s metric %d onlink",
                  OPTIFI_GATEWAY_IP,
                  m_name,
                  DEFAULT_ROUTE_METRIC);
    execPriv(rawCmd);

    std::snprintf(rawCmd,
                  sizeof(rawCmd),
                  "ip route replace %s via %s dev %s onlink",
                  OPTIFI_DIAG_ROUTE_IP,
                  OPTIFI_GATEWAY_IP,
                  m_name);
    execPriv(rawCmd);

    // 7. Daily-driver DNS: use systemd-resolved per-link DNS when active, else back up /etc/resolv.conf
    m_usingSystemdResolved =
        (std::system("command -v systemctl >/dev/null 2>&1 && systemctl is-active --quiet systemd-resolved") == 0);
    m_networkConfigured = true;
    ensureDailyDriverDns(true);
}

bool LINUX_ADAPTER::fileContains(const char* path, const char* needle) {
    if (!path || !needle || needle[0] == '\0') {
        return false;
    }
    FILE* f = std::fopen(path, "r");
    if (!f) {
        return false;
    }
    char buf[512]{};
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = '\0';
    return std::strstr(buf, needle) != nullptr;
}

void LINUX_ADAPTER::ensureDailyDriverDns(bool forceConfigure) {
    if (!m_networkConfigured) {
        return;
    }

    char rawCmd[NET_CMD_BUF_SIZE];
    char privCmd[NET_CMD_BUF_SIZE + 16];
    auto execPriv = [&](const char* cmd) {
        formatPrivilegedCmd(privCmd, sizeof(privCmd), cmd);
        runNetCommand(privCmd);
    };

    if (m_usingSystemdResolved) {
        if (!forceConfigure) {
            return;
        }
        std::snprintf(rawCmd,
                      sizeof(rawCmd),
                      "resolvectl dns %s %s %s >/dev/null 2>&1 || true",
                      m_name,
                      OPTIFI_DNS_PRIMARY,
                      OPTIFI_DNS_SECONDARY);
        execPriv(rawCmd);
        std::snprintf(rawCmd, sizeof(rawCmd), "resolvectl domain %s ~. >/dev/null 2>&1 || true", m_name);
        execPriv(rawCmd);
        return;
    }

    struct stat st{};
    if (lstat("/etc/resolv.conf", &st) == 0 && S_ISLNK(st.st_mode)) {
        return;
    }
    if (!forceConfigure && fileContains("/etc/resolv.conf", OPTIFI_DNS_PRIMARY)) {
        return;
    }

    if (geteuid() == 0) {
        struct stat bakSt{};
        if (lstat(SAVED_RESOLV_BACKUP_PATH, &bakSt) != 0 &&
            !fileContains("/etc/resolv.conf", "# OptiFi daily-driver DNS")) {
            FILE* src = std::fopen("/etc/resolv.conf", "rb");
            FILE* dst = std::fopen(SAVED_RESOLV_BACKUP_PATH, "wb");
            if (dst) {
                if (src) {
                    char copyBuf[512];
                    size_t readLen = 0;
                    while ((readLen = std::fread(copyBuf, 1, sizeof(copyBuf), src)) > 0) {
                        std::fwrite(copyBuf, 1, readLen, dst);
                    }
                }
                std::fclose(dst);
            }
            if (src) {
                std::fclose(src);
            }
        }
        FILE* out = std::fopen("/etc/resolv.conf", "w");
        if (out) {
            std::fprintf(out,
                         "# OptiFi daily-driver DNS\nnameserver %s\nnameserver %s\n",
                         OPTIFI_DNS_PRIMARY,
                         OPTIFI_DNS_SECONDARY);
            std::fclose(out);
            if (!forceConfigure) {
                OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER,
                                "Restored OptiFi daily-driver DNS (%s, %s) after host network change.",
                                OPTIFI_DNS_PRIMARY,
                                OPTIFI_DNS_SECONDARY);
            }
        }
        return;
    }

    std::snprintf(
        rawCmd,
        sizeof(rawCmd),
        "sh -c '[ ! -L /etc/resolv.conf ] && { [ -e %s ] || grep -q \"# OptiFi daily-driver DNS\" /etc/resolv.conf 2>/dev/null || cp -a /etc/resolv.conf %s 2>/dev/null; } && printf \"# OptiFi daily-driver DNS\\nnameserver %s\\nnameserver %s\\n\" > /etc/resolv.conf' 2>/dev/null || true",
        SAVED_RESOLV_BACKUP_PATH,
        SAVED_RESOLV_BACKUP_PATH,
        OPTIFI_DNS_PRIMARY,
        OPTIFI_DNS_SECONDARY);
    execPriv(rawCmd);
}

void LINUX_ADAPTER::maintainSession() {
    ensureDailyDriverDns(false);
}

void LINUX_ADAPTER::cleanupNetworkState() {
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Cleaning up routes and virtual interface %s...", m_name);
    char rawCmd[NET_CMD_BUF_SIZE];
    char privCmd[NET_CMD_BUF_SIZE + 16];
    auto execPriv = [&](const char* cmd) {
        formatPrivilegedCmd(privCmd, sizeof(privCmd), cmd);
        runNetCommand(privCmd);
    };

    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del %s dev %s 2>/dev/null || true", OPTIFI_DIAG_ROUTE_IP, m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip route del default dev %s 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip neigh del %s dev %s 2>/dev/null || true", OPTIFI_GATEWAY_IP, m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "resolvectl revert %s >/dev/null 2>&1 || true", m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip addr flush dev %s 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip link set dev %s down 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    std::snprintf(rawCmd, sizeof(rawCmd), "ip tuntap del dev %s mode tap 2>/dev/null || true", m_name);
    execPriv(rawCmd);

    if (geteuid() == 0) {
        struct stat resSt{};
        if (lstat("/etc/resolv.conf", &resSt) == 0 && !S_ISLNK(resSt.st_mode)) {
            if (lstat(SAVED_RESOLV_BACKUP_PATH, &resSt) == 0 &&
                !fileContains(SAVED_RESOLV_BACKUP_PATH, "# OptiFi daily-driver DNS")) {
                FILE* src = std::fopen(SAVED_RESOLV_BACKUP_PATH, "rb");
                FILE* dst = std::fopen("/etc/resolv.conf", "wb");
                if (src && dst) {
                    char copyBuf[512];
                    size_t n = 0;
                    while ((n = std::fread(copyBuf, 1, sizeof(copyBuf), src)) > 0) {
                        std::fwrite(copyBuf, 1, n, dst);
                    }
                }
                if (src) std::fclose(src);
                if (dst) std::fclose(dst);
            } else if (fileContains("/etc/resolv.conf", "# OptiFi daily-driver DNS")) {
                std::remove("/etc/resolv.conf");
            }
        }
        std::remove(SAVED_RESOLV_BACKUP_PATH);
    } else {
        std::snprintf(
            rawCmd,
            sizeof(rawCmd),
            "sh -c 'if [ ! -L /etc/resolv.conf ]; then if [ -f %s ] && ! grep -q \"# OptiFi daily-driver DNS\" %s; then cp -a %s /etc/resolv.conf; elif grep -q \"# OptiFi daily-driver DNS\" /etc/resolv.conf 2>/dev/null; then rm -f /etc/resolv.conf; fi; fi; rm -f %s' 2>/dev/null || true",
            SAVED_RESOLV_BACKUP_PATH,
            SAVED_RESOLV_BACKUP_PATH,
            SAVED_RESOLV_BACKUP_PATH,
            SAVED_RESOLV_BACKUP_PATH);
        execPriv(rawCmd);
    }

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
            execPriv(rawCmd);
        }
    }

    execPriv("nmcli general reload dns-full >/dev/null 2>&1 || true");
    execPriv("systemctl try-reload-or-restart systemd-resolved >/dev/null 2>&1 || true");
    std::remove(SAVED_ROUTES_BACKUP_PATH);
}

void LINUX_ADAPTER::runNetCommand(const char* cmd) {
    const int rc = std::system(cmd);
    OPTIFI_UNUSED(rc);
}
