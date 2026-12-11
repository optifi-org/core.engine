#include "hardware/mock_hardware.h"
#include "config/engine_constants.h"
#include "config/optifi_macros.h"

bool MOCK_HARDWARE::initialize() {
    m_connected = true;
    OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "MOCK: Initialized");
    return true;
}

void MOCK_HARDWARE::sendPacket(const uint8_t* data, uint32_t size) {
    OPTIFI_UNUSED(data);
    OPTIFI_UNUSED(size);
}

int MOCK_HARDWARE::readPacket(uint8_t* buffer, uint32_t maxSize) {
    OPTIFI_UNUSED(buffer);
    OPTIFI_UNUSED(maxSize);
    return 0;
}

bool MOCK_HARDWARE::isConnected() const {
    return m_connected;
}

void MOCK_HARDWARE::disconnect() {
    m_connected = false;
    OPTIFI_LOG_INFO(OPTIFI_TAG_HW, "MOCK: Disconnected");
}
