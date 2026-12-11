#pragma once

#include <memory>
#include "adapter/i_adapter.h"
#include "hardware/i_hardware.h"
#include "ipc/i_ipc_server.h"

std::unique_ptr<I_ADAPTER> create_adapter(const char* name);
std::unique_ptr<I_IPC_SERVER> create_ipc_server(const char* path);
std::unique_ptr<I_HARDWARE> create_hardware();
