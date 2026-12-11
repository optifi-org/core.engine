/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#pragma once

#include <memory>
#include "adapter/i_adapter.h"
#include "hardware/i_hardware.h"
#include "ipc/i_ipc_server.h"

std::unique_ptr<I_ADAPTER> create_adapter(const char* name);
std::unique_ptr<I_IPC_SERVER> create_ipc_server(const char* path);
std::unique_ptr<I_HARDWARE> create_hardware();
