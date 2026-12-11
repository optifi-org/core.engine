#pragma once

#include <cstdint>

class I_HARDWARE {
public:
    virtual ~I_HARDWARE() = default;
    virtual bool initialize() = 0;
    virtual void sendPacket(const uint8_t* data, uint32_t size) = 0;

    /**
     * @brief Reads a packet from the hardware.
     * @return Number of bytes read, or 0 if no data, or -1 on error.
     */
    virtual int readPacket(uint8_t* buffer, uint32_t maxSize) = 0;
    virtual bool isConnected() const = 0;
    virtual void disconnect() = 0;
};
