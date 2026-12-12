/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <cstddef>
#include <cstdint>

// --- Protocol Constants ---
constexpr uint8_t OPTIFI_MAGIC_B0 = 'O';
constexpr uint8_t OPTIFI_MAGIC_B1 = 'P';
constexpr uint8_t OPTIFI_MAGIC_B2 = 'T';
constexpr uint8_t OPTIFI_MAGIC_B3 = 'I';

constexpr size_t OPTIFI_HEADER_SIZE = 7;
constexpr size_t OPTIFI_MAX_PAYLOAD_SIZE = 2048;
constexpr size_t OPTIFI_IO_BUFFER_SIZE = 8192;
constexpr size_t OPTIFI_MIN_ETH_FRAME_SIZE = 14;
constexpr size_t OPTIFI_MAC_ADDR_LEN = 6;

constexpr uint8_t OPTIFI_PKT_DATA = 0x00;
constexpr uint8_t OPTIFI_PKT_CONTROL = 0x01;
constexpr uint8_t OPTIFI_PKT_STATUS = 0x02;
constexpr uint8_t OPTIFI_PKT_CREDIT = 0x03;
constexpr uint8_t OPTIFI_PKT_LOG_BIN = 0x04;
constexpr uint8_t OPTIFI_PKT_WIFI_BIN = 0x05;
constexpr uint8_t OPTIFI_PKT_SYS_BIN = 0x06;
constexpr uint8_t OPTIFI_PKT_WIFI_CFG = 0x07;
constexpr uint8_t OPTIFI_PKT_SCAN_BIN = 0x08;
constexpr uint8_t OPTIFI_CTRL_SCAN = 0x10;
constexpr uint8_t OPTIFI_CTRL_SET_MODE = 0x12;
constexpr uint8_t OPTIFI_CTRL_FORGET_WIFI = 0x13;

#ifndef OPTIFI_BUILD_SERIES_STR
#define OPTIFI_BUILD_SERIES_STR "Standalone"
#endif

#ifndef OPTIFI_USB_VID_OVERRIDE
#define OPTIFI_USB_VID_OVERRIDE 0x303A
#endif

#ifndef OPTIFI_USB_PID_OVERRIDE
#define OPTIFI_USB_PID_OVERRIDE 0x4001
#endif

#ifndef OPTIFI_STATIC_IP_OVERRIDE
#define OPTIFI_STATIC_IP_OVERRIDE "10.137.137.1"
#endif

#ifndef OPTIFI_GATEWAY_IP_OVERRIDE
#define OPTIFI_GATEWAY_IP_OVERRIDE "10.137.137.2"
#endif

constexpr char OPTIFI_BUILD_SERIES[] = OPTIFI_BUILD_SERIES_STR;

// --- USB Hardware Constants ---
constexpr uint16_t OPTIFI_USB_VID = OPTIFI_USB_VID_OVERRIDE;
constexpr uint16_t OPTIFI_USB_PID = OPTIFI_USB_PID_OVERRIDE;
constexpr uint8_t OPTIFI_USB_EP_OUT = 0x01;
constexpr uint8_t OPTIFI_USB_EP_IN = 0x81;
constexpr uint8_t OPTIFI_USB_INTERFACE_IDX = 0;
constexpr unsigned int OPTIFI_USB_SEND_TIMEOUT_MS = 10;
constexpr unsigned int OPTIFI_USB_READ_TIMEOUT_MS = 15;

// --- Hot Data-Plane Loop & Framing Constants ---
constexpr uint32_t OPTIFI_SESSION_BUFFER_SIZE = 0x100000;
constexpr int OPTIFI_ADAPTER_READ_BATCH_LIMIT = 32;
constexpr int OPTIFI_USB_READ_BATCH_LIMIT = 32;
constexpr int OPTIFI_SLEEP_PERFORMANCE_US = 0;
constexpr int OPTIFI_SLEEP_BATTERY_US = 1000;
constexpr int OPTIFI_SLEEP_BALANCED_US = 100;
constexpr uint32_t OPTIFI_DEFAULT_CREDITS = 32;

// --- Cold Control, Telemetry & Watchdog Plane Constants ---
constexpr int OPTIFI_CONTROL_LOOP_INTERVAL_MS = 20;
constexpr int OPTIFI_HW_RECONNECT_INTERVAL_SEC = 5;
constexpr int OPTIFI_STATS_INTERVAL_SEC = 1;
constexpr int OPTIFI_WATCHDOG_INTERVAL_SEC = 1;
constexpr int OPTIFI_DEBUG_LOOP_LOG_LIMIT = 5;
constexpr uint64_t OPTIFI_DUMMY_CPU_COST_US = 50;

#ifndef OPTIFI_DEFAULT_DIAG_TRACE
#define OPTIFI_DEFAULT_DIAG_TRACE 0
#endif

// --- Network & Platform Defaults ---
constexpr char OPTIFI_STATIC_IP[] = OPTIFI_STATIC_IP_OVERRIDE;
constexpr char OPTIFI_GATEWAY_IP[] = OPTIFI_GATEWAY_IP_OVERRIDE;
constexpr char OPTIFI_SUBNET_MASK[] = "255.255.255.0";
constexpr int OPTIFI_PREFIX_LEN = 24;
constexpr int OPTIFI_ADAPTER_MTU = 1500;
constexpr int OPTIFI_TAP_TXQUEUELEN = 64;
constexpr char OPTIFI_DIAG_ROUTE_IP[] = "8.8.8.8/32";
constexpr char OPTIFI_DNS_PRIMARY[] = "1.1.1.1";
constexpr char OPTIFI_DNS_SECONDARY[] = "8.8.8.8";
constexpr char OPTIFI_DNS_SERVERS[] = "1.1.1.1,8.8.8.8";
constexpr char OPTIFI_HOST_MAC_STR[] = "02:00:00:13:37:00";
constexpr char OPTIFI_USB_MAC_STR[] = "02:00:00:13:37:01";

constexpr uint8_t OPTIFI_HOST_MAC[OPTIFI_MAC_ADDR_LEN] = {0x02, 0x00, 0x00, 0x13, 0x37, 0x00};
constexpr uint8_t OPTIFI_USB_MAC[OPTIFI_MAC_ADDR_LEN] = {0x02, 0x00, 0x00, 0x13, 0x37, 0x01};
constexpr uint16_t OPTIFI_ETH_TYPE_IPV4 = 0x0800;
constexpr uint16_t OPTIFI_ETH_TYPE_ARP = 0x0806;
constexpr uint16_t OPTIFI_ETH_TYPE_IPV6 = 0x86DD;

// --- Platform-Specific Config Strings ---
constexpr char OPTIFI_LINUX_IPC_PATH[] = "/tmp/optifi.sock";
constexpr char OPTIFI_LINUX_ADAPTER_NAME[] = "optifi0";
constexpr char OPTIFI_LINUX_OFLOG_PATH[] = "/tmp/optifi_session.oflog";
constexpr char OPTIFI_WIN_IPC_PATH[] = "\\\\.\\pipe\\OptiFiCommandPipe";
constexpr char OPTIFI_WIN_ADAPTER_NAME[] = "OptiFi";
constexpr char OPTIFI_WIN_OFLOG_PATH[] = "optifi_session.oflog";
constexpr char OPTIFI_OFLOG_PATH_ENV[] = "OPTIFI_OFLOG_PATH";
constexpr wchar_t OPTIFI_WIN_TUNNEL_TYPE[] = L"OptiFi";
constexpr char OPTIFI_WINTUN_DLL_NAME[] = "wintun.dll";

// --- IPC Protocol Strings ---
constexpr size_t OPTIFI_IPC_CMD_BUF_SIZE = 256;
constexpr size_t OPTIFI_IPC_MSG_BUF_SIZE = 2048;
constexpr int OPTIFI_IPC_POLL_TIMEOUT_MS = 500;
constexpr int OPTIFI_IPC_CLIENT_POLL_MS = 100;
constexpr int OPTIFI_WIN_PIPE_BUF_SIZE = 2048;
constexpr int OPTIFI_WIN_PIPE_IDLE_SLEEP_MS = 10;

constexpr char OPTIFI_IPC_CMD_SET_BATTERY[] = "SET_BATTERY";
constexpr char OPTIFI_IPC_CMD_SET_PERFORMANCE[] = "SET_PERFORMANCE";
constexpr char OPTIFI_IPC_CMD_SET_BALANCED[] = "SET_BALANCED";
constexpr char OPTIFI_IPC_CMD_SCAN_WIFI[] = "SCAN_WIFI";
constexpr char OPTIFI_IPC_CMD_CONNECT_WIFI[] = "CONNECT_WIFI";
constexpr char OPTIFI_IPC_CMD_FORGET_WIFI[] = "FORGET_WIFI";
constexpr char OPTIFI_IPC_CMD_SET_TRACE[] = "SET_TRACE";
constexpr char OPTIFI_IPC_CMD_SHUTDOWN_BRIDGE[] = "SHUTDOWN_BRIDGE";

constexpr char OPTIFI_IPC_PREFIX_TELEMETRY[] = "TELEMETRY";
constexpr char OPTIFI_IPC_PREFIX_MSG[] = "MSG";
constexpr char OPTIFI_IPC_PREFIX_BRIDGE_STATS[] = "BRIDGE_STATS";
constexpr char OPTIFI_IPC_PREFIX_PKT_STATS[] = "PKT_STATS";
constexpr char OPTIFI_IPC_PREFIX_PKT_EVENT[] = "PKT_EVENT";
constexpr char OPTIFI_IPC_PREFIX_HW_STATUS[] = "HW_STATUS";
constexpr char OPTIFI_IPC_PREFIX_WIFI_STATUS[] = "WIFI_STATUS";
constexpr char OPTIFI_IPC_PREFIX_WIFI_SCAN[] = "WIFI_SCAN";
constexpr char OPTIFI_IPC_PREFIX_ESP_SYS[] = "ESP_SYS";

// --- Binary Log Event IDs (Host events >= 100, ESP events 1..99) ---
constexpr uint8_t OPTIFI_LOG_LVL_ERR = 0;
constexpr uint8_t OPTIFI_LOG_LVL_WARN = 1;
constexpr uint8_t OPTIFI_LOG_LVL_INFO = 2;

constexpr uint8_t OPTIFI_LOG_TAG_CORE = 0;
constexpr uint8_t OPTIFI_LOG_TAG_USB = 1;
constexpr uint8_t OPTIFI_LOG_TAG_WIFI = 2;
constexpr uint8_t OPTIFI_LOG_TAG_BRIDGE = 3;
constexpr uint8_t OPTIFI_LOG_TAG_NET = 4;

constexpr uint16_t OPTIFI_EVT_ESP_USB_MODE = 3;
constexpr uint16_t OPTIFI_EVT_ESP_WIFI_DISC = 6;
constexpr uint16_t OPTIFI_EVT_HOST_ENGINE_START = 100;
constexpr uint16_t OPTIFI_EVT_HOST_ENGINE_STOP = 101;
constexpr uint16_t OPTIFI_EVT_HOST_USB_CONNECTED = 102;
constexpr uint16_t OPTIFI_EVT_HOST_USB_DISCONNECTED = 103;
constexpr uint16_t OPTIFI_EVT_HOST_SET_PRESET = 104;
constexpr uint16_t OPTIFI_EVT_HOST_SCAN_WIFI = 105;
constexpr uint16_t OPTIFI_EVT_HOST_PKT_DROP = 106;
constexpr uint16_t OPTIFI_EVT_HOST_CONNECT_WIFI = 107;
constexpr uint16_t OPTIFI_EVT_HOST_FORGET_WIFI = 108;

// --- Log Tags ---
constexpr char OPTIFI_TAG_CORE[] = "CORE";
constexpr char OPTIFI_TAG_LOOP[] = "LOOP";
constexpr char OPTIFI_TAG_STATS[] = "CORE STATS";
constexpr char OPTIFI_TAG_WATCHDOG[] = "WATCHDOG";
constexpr char OPTIFI_TAG_USB[] = "USB";
constexpr char OPTIFI_TAG_ADAPTER[] = "ADAPTER";
constexpr char OPTIFI_TAG_IPC[] = "IPC";
constexpr char OPTIFI_TAG_PAL[] = "PAL";
constexpr char OPTIFI_TAG_HW[] = "HW";
constexpr char OPTIFI_TAG_TAP_TO_USB[] = "TAP >> USB";
constexpr char OPTIFI_TAG_USB_TO_TAP[] = "USB >> TAP";
