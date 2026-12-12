/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "windows_adapter.h"
#include "ethernet_frame_shim.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

static constexpr size_t PS_CMD_BUF_SIZE = 2048;

WINDOWS_ADAPTER::WINDOWS_ADAPTER(const char* name) {
    if (name) {
        size_t i = 0;
        const size_t maxChars = OPTIFI_ARRAY_LEN(m_name) - 1;
        while (name[i] != '\0' && i < maxChars) {
            m_name[i] = static_cast<wchar_t>(static_cast<unsigned char>(name[i]));
            i++;
        }
        m_name[i] = L'\0';
    }
}

WINDOWS_ADAPTER::~WINDOWS_ADAPTER() {
    shutdown();
}

bool WINDOWS_ADAPTER::initialize() {
    if (!m_wintun.load()) {
        return false;
    }

    m_adapter = m_wintun.createAdapter(m_name, OPTIFI_WIN_TUNNEL_TYPE, nullptr);
    if (!m_adapter) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER,
                       "CRITICAL: Failed to create Wintun adapter. Error: %lu",
                       static_cast<unsigned long>(GetLastError()));
        OPTIFI_LOG_ERR(OPTIFI_TAG_ADAPTER, "Are you running as Administrator?");
        return false;
    }

    configureNetwork();
    m_networkConfigured = true;
    return true;
}

bool WINDOWS_ADAPTER::startSession(uint32_t bufferSize) {
    if (!m_wintun.isLoaded() || !m_adapter) {
        return false;
    }

    m_session = m_wintun.startSession(m_adapter, static_cast<DWORD>(bufferSize));
    if (m_session) {
        m_waitEvent = m_wintun.getReadWaitEvent(m_session);
    }

    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER,
                    "Wintun session %s. waitEvent=%p",
                    m_session ? "started" : "failed",
                    m_waitEvent);
    return m_session != nullptr;
}

void WINDOWS_ADAPTER::shutdown() {
    if (m_networkConfigured) {
        cleanupNetwork();
        m_networkConfigured = false;
    }
    if (m_session && m_wintun.endSession) {
        m_wintun.endSession(m_session);
        m_session = nullptr;
    }
    if (m_adapter && m_wintun.closeAdapter) {
        m_wintun.closeAdapter(m_adapter);
        m_adapter = nullptr;
    }
    m_waitEvent = nullptr;
    m_wintun.unload();
}

uint8_t* WINDOWS_ADAPTER::readPacket(uint32_t* outPacketSize) {
    if (!outPacketSize || !m_session || !m_wintun.receivePacket) {
        return nullptr;
    }

    DWORD wintunSize = 0;
    BYTE* packet = m_wintun.receivePacket(m_session, &wintunSize);
    if (!packet || wintunSize == 0) {
        *outPacketSize = 0;
        if (packet && m_wintun.releaseReceivePacket) {
            m_wintun.releaseReceivePacket(m_session, packet);
        }
        return nullptr;
    }

    uint32_t wrappedSize = 0;
    const bool ok = ETHERNET_FRAME_SHIM::wrapIpPacket(
        packet,
        static_cast<uint32_t>(wintunSize),
        m_rxFrame,
        static_cast<uint32_t>(sizeof(m_rxFrame)),
        &wrappedSize);

    m_wintun.releaseReceivePacket(m_session, packet);
    if (!ok) {
        *outPacketSize = 0;
        return nullptr;
    }

    *outPacketSize = wrappedSize;
    return m_rxFrame;
}

void WINDOWS_ADAPTER::releasePacket(const uint8_t* packet) {
    OPTIFI_UNUSED(packet);
}

bool WINDOWS_ADAPTER::sendPacket(const uint8_t* packet, uint32_t packetSize) {
    if (!m_session || !m_wintun.allocateSendPacket || !m_wintun.sendPacket) {
        return false;
    }

    const uint8_t* payload = nullptr;
    uint32_t payloadSize = 0;
    ETHERNET_FRAME_SHIM::unwrapEthernetFrame(packet, packetSize, &payload, &payloadSize);

    if (!payload || payloadSize == 0) {
        return false;
    }

    BYTE* buf = m_wintun.allocateSendPacket(m_session, static_cast<DWORD>(payloadSize));
    if (!buf) {
        return false;
    }

    std::memcpy(buf, payload, payloadSize);
    m_wintun.sendPacket(m_session, buf);
    return true;
}

void WINDOWS_ADAPTER::configureNetwork() const {
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER,
                    "Configuring Wintun adapter (IP=%s/%d, GW=%s)...",
                    OPTIFI_STATIC_IP,
                    OPTIFI_PREFIX_LEN,
                    OPTIFI_GATEWAY_IP);

    char psScript[PS_CMD_BUF_SIZE];
    std::snprintf(
        psScript,
        sizeof(psScript),
        "$a=Get-NetAdapter | Where-Object { $_.InterfaceDescription -like 'OptiFi Tunnel*' -or $_.Name -like 'OptiFi*' } | Sort-Object ifIndex -Descending | Select-Object -First 1; "
        "if (-not $a) { Write-Error 'OptiFi Wintun adapter not found'; exit 1 }; "
        "Get-NetIPAddress -InterfaceIndex $a.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue | Remove-NetIPAddress -Confirm:$false -ErrorAction SilentlyContinue; "
        "New-NetIPAddress -InterfaceIndex $a.ifIndex -IPAddress %s -PrefixLength %d -DefaultGateway %s -ErrorAction Stop | Out-Null; "
        "Set-NetIPInterface -InterfaceIndex $a.ifIndex -AutomaticMetric Disabled -InterfaceMetric 1 -ErrorAction Stop; "
        "Set-DnsClientServerAddress -InterfaceIndex $a.ifIndex -ServerAddresses %s -ErrorAction SilentlyContinue; "
        "Get-NetRoute -InterfaceIndex $a.ifIndex -DestinationPrefix '0.0.0.0/0' -ErrorAction SilentlyContinue | Remove-NetRoute -Confirm:$false -ErrorAction SilentlyContinue; "
        "New-NetRoute -InterfaceIndex $a.ifIndex -DestinationPrefix '0.0.0.0/0' -NextHop %s -RouteMetric 1 -ErrorAction Stop | Out-Null; "
        "Write-Host ('Configured ' + $a.Name + ' / ifIndex=' + $a.ifIndex)",
        OPTIFI_STATIC_IP,
        OPTIFI_PREFIX_LEN,
        OPTIFI_GATEWAY_IP,
        OPTIFI_DNS_SERVERS,
        OPTIFI_GATEWAY_IP);
    runPowershellCommand(psScript);

    // Keep a known diagnostic route available even if Windows deprioritizes the default route.
    std::snprintf(
        psScript,
        sizeof(psScript),
        "Get-NetRoute -DestinationPrefix '%s' -ErrorAction SilentlyContinue | Remove-NetRoute -Confirm:$false -ErrorAction SilentlyContinue; "
        "New-NetRoute -DestinationPrefix '%s' -NextHop %s -InterfaceAlias (Get-NetAdapter | Where-Object { $_.InterfaceDescription -like 'OptiFi Tunnel*' -or $_.Name -like 'OptiFi*' } | Sort-Object ifIndex -Descending | Select-Object -First 1).Name -RouteMetric 1 -ErrorAction SilentlyContinue | Out-Null",
        OPTIFI_DIAG_ROUTE_IP,
        OPTIFI_DIAG_ROUTE_IP,
        OPTIFI_GATEWAY_IP);
    runPowershellCommand(psScript);
}

void WINDOWS_ADAPTER::cleanupNetwork() const {
    OPTIFI_LOG_INFO(OPTIFI_TAG_ADAPTER, "Cleaning up Wintun routes and DNS cache...");
    char psScript[PS_CMD_BUF_SIZE];
    std::snprintf(
        psScript,
        sizeof(psScript),
        "Get-NetRoute -DestinationPrefix '%s' -ErrorAction SilentlyContinue | Remove-NetRoute -Confirm:$false -ErrorAction SilentlyContinue; "
        "$a=Get-NetAdapter | Where-Object { $_.InterfaceDescription -like 'OptiFi Tunnel*' -or $_.Name -like 'OptiFi*' } -ErrorAction SilentlyContinue; "
        "if ($a) { "
        "Get-NetRoute -InterfaceIndex $a.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue | Remove-NetRoute -Confirm:$false -ErrorAction SilentlyContinue; "
        "Set-DnsClientServerAddress -InterfaceIndex $a.ifIndex -ResetServerAddresses -ErrorAction SilentlyContinue; "
        "Get-NetIPAddress -InterfaceIndex $a.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue | Remove-NetIPAddress -Confirm:$false -ErrorAction SilentlyContinue "
        "}; "
        "Clear-DnsClientCache -ErrorAction SilentlyContinue",
        OPTIFI_DIAG_ROUTE_IP);
    runPowershellCommand(psScript);
}

bool WINDOWS_ADAPTER::runSystemCommand(const char* command) {
    OPTIFI_LOG_INFO(OPTIFI_TAG_PAL, "%s", command);
    const int code = std::system(command);
    if (code != 0) {
        OPTIFI_LOG_ERR(OPTIFI_TAG_PAL, "Command failed with exit code %d: %s", code, command);
        return false;
    }
    return true;
}

bool WINDOWS_ADAPTER::runPowershellCommand(const char* script) {
    char cmdBuf[PS_CMD_BUF_SIZE + 64];
    std::snprintf(cmdBuf,
                  sizeof(cmdBuf),
                  "powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"%s\"",
                  script);
    return runSystemCommand(cmdBuf);
}
