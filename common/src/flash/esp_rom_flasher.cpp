/*
 * Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
 * Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
 * External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.
 */

#include "flash/esp_rom_flasher.h"
#include "config/optifi_macros.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winreg.h>
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#endif

static void appendU32Le(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFU));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFU));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFU));
}

uint32_t ESP_ROM_FLASHER::computeChecksum(const uint8_t* data, size_t len) {
    uint8_t chk = CHECKSUM_MAGIC;
    if (data) {
        for (size_t i = 0; i < len; i++) {
            chk ^= data[i];
        }
    }
    return static_cast<uint32_t>(chk);
}

std::vector<uint8_t> ESP_ROM_FLASHER::slipEncode(const uint8_t* raw, size_t len) {
    size_t encodedLen = 2; // leading + trailing SLIP_END
    if (raw) {
        for (size_t i = 0; i < len; i++) {
            const uint8_t b = raw[i];
            encodedLen += (b == SLIP_END || b == SLIP_ESC) ? 2U : 1U;
        }
    }
    std::vector<uint8_t> out(encodedLen);
    size_t pos = 0;
    out[pos++] = SLIP_END;
    if (raw) {
        for (size_t i = 0; i < len; i++) {
            const uint8_t b = raw[i];
            if (b == SLIP_END) {
                out[pos++] = SLIP_ESC;
                out[pos++] = SLIP_ESC_END;
            } else if (b == SLIP_ESC) {
                out[pos++] = SLIP_ESC;
                out[pos++] = SLIP_ESC_ESC;
            } else {
                out[pos++] = b;
            }
        }
    }
    out[pos++] = SLIP_END;
    return out;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildCommandFrame(uint8_t op,
                                                        const uint8_t* payload,
                                                        size_t payloadLen,
                                                        uint32_t checksum) {
    std::vector<uint8_t> raw(8 + payloadLen);
    raw[0] = 0x00; // direction = request
    raw[1] = op;
    raw[2] = static_cast<uint8_t>(payloadLen & 0xFFU);
    raw[3] = static_cast<uint8_t>((payloadLen >> 8) & 0xFFU);
    raw[4] = static_cast<uint8_t>(checksum & 0xFFU);
    raw[5] = static_cast<uint8_t>((checksum >> 8) & 0xFFU);
    raw[6] = static_cast<uint8_t>((checksum >> 16) & 0xFFU);
    raw[7] = static_cast<uint8_t>((checksum >> 24) & 0xFFU);
    if (payload && payloadLen > 0) {
        std::memcpy(raw.data() + 8, payload, payloadLen);
    }
    return slipEncode(raw.data(), raw.size());
}

bool ESP_ROM_FLASHER::parseResponseFrame(const uint8_t* raw, size_t rawLen, ESP_ROM_RESPONSE* outResp) {
    if (!raw || !outResp || rawLen < 8) {
        return false;
    }
    if (raw[0] != 0x01) {
        return false;
    }
    outResp->op = raw[1];
    outResp->size = OPTIFI_READ_U16_LE(&raw[2]);
    outResp->value = OPTIFI_READ_U32_LE(&raw[4]);
    outResp->body.assign(raw + 8, raw + rawLen);
    if (outResp->body.size() >= 2) {
        outResp->status = outResp->body[0];
        outResp->error = outResp->body[1];
        outResp->ok = (outResp->status == 0);
    } else {
        outResp->status = 1;
        outResp->error = 0xFF;
        outResp->ok = false;
    }
    return true;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildSyncPayload() {
    std::vector<uint8_t> p;
    p.reserve(36);
    p.push_back(0x07);
    p.push_back(0x07);
    p.push_back(0x12);
    p.push_back(0x20);
    p.insert(p.end(), 32, 0x55);
    return p;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildSpiAttachPayload() {
    return std::vector<uint8_t>(8, 0x00);
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildSpiSetParamsPayload(uint32_t totalFlashBytes) {
    std::vector<uint8_t> p;
    p.reserve(24);
    appendU32Le(p, 0U);              // fl_id
    appendU32Le(p, totalFlashBytes); // total_size
    appendU32Le(p, 65536U);          // block_size
    appendU32Le(p, 4096U);           // sector_size
    appendU32Le(p, 256U);            // page_size
    appendU32Le(p, 0xFFFFU);         // status_mask
    return p;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildChangeBaudPayload(uint32_t newBaud, uint32_t oldBaud) {
    std::vector<uint8_t> p;
    p.reserve(8);
    appendU32Le(p, newBaud);
    appendU32Le(p, oldBaud);
    return p;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildFlashBeginPayload(uint32_t eraseSize,
                                                             uint32_t numBlocks,
                                                             uint32_t blockSize,
                                                             uint32_t offset) {
    std::vector<uint8_t> p;
    p.reserve(20);
    appendU32Le(p, eraseSize);
    appendU32Le(p, numBlocks);
    appendU32Le(p, blockSize);
    appendU32Le(p, offset);
    appendU32Le(p, 0U); // unencrypted ROM download flag for ESP32-S3
    return p;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildFlashDataPayload(const uint8_t* block,
                                                            size_t len,
                                                            uint32_t seq) {
    std::vector<uint8_t> p;
    p.reserve(16 + len);
    appendU32Le(p, static_cast<uint32_t>(len));
    appendU32Le(p, seq);
    appendU32Le(p, 0U);
    appendU32Le(p, 0U);
    if (block && len > 0) {
        p.insert(p.end(), block, block + len);
    }
    return p;
}

std::vector<uint8_t> ESP_ROM_FLASHER::buildFlashEndPayload(bool reboot) {
    std::vector<uint8_t> p;
    p.reserve(4);
    appendU32Le(p, reboot ? 0U : 1U);
    return p;
}

namespace {

class SERIAL_PORT_LINK {
public:
    ~SERIAL_PORT_LINK() { closePort(); }

    bool openPort(const std::string& path, uint32_t baud, std::string* err) {
        closePort();
#ifdef _WIN32
        std::string devPath = path;
        if (devPath.rfind("\\\\.\\", 0) != 0) {
            devPath = "\\\\.\\" + devPath;
        }
        m_handle = CreateFileA(
            devPath.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (m_handle == INVALID_HANDLE_VALUE) {
            if (err) {
                *err = "Cannot open COM port '" + path + "' (err=" + std::to_string(GetLastError()) + ")";
            }
            return false;
        }
        SetupComm(m_handle, 8192, 8192);
        COMMTIMEOUTS timeouts{};
        timeouts.ReadIntervalTimeout = 5;
        timeouts.ReadTotalTimeoutMultiplier = 0;
        timeouts.ReadTotalTimeoutConstant = 40;
        timeouts.WriteTotalTimeoutMultiplier = 0;
        timeouts.WriteTotalTimeoutConstant = 1000;
        SetCommTimeouts(m_handle, &timeouts);
        if (!setBaud(baud, err)) {
            closePort();
            return false;
        }
        flushInput();
        return true;
#else
        m_fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (m_fd < 0) {
            if (err) {
                *err = "Cannot open serial port '" + path + "': " + std::strerror(errno);
            }
            return false;
        }
        if (!setBaud(baud, err)) {
            closePort();
            return false;
        }
        return true;
#endif
    }

    void closePort() {
#ifdef _WIN32
        if (m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
            m_handle = INVALID_HANDLE_VALUE;
        }
#else
        if (m_fd >= 0) {
            ::close(m_fd);
            m_fd = -1;
        }
#endif
    }

    bool setBaud(uint32_t baud, std::string* err = nullptr) {
#ifdef _WIN32
        DCB dcb{};
        dcb.DCBlength = sizeof(dcb);
        if (!GetCommState(m_handle, &dcb)) {
            if (err) *err = "GetCommState failed";
            return false;
        }
        dcb.BaudRate = baud;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fParity = FALSE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fDsrSensitivity = FALSE;
        dcb.fOutX = FALSE;
        dcb.fInX = FALSE;
        dcb.fErrorChar = FALSE;
        dcb.fNull = FALSE;
        dcb.fAbortOnError = FALSE;
        dcb.fTXContinueOnXoff = TRUE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        dcb.fDtrControl = DTR_CONTROL_DISABLE;
        if (!SetCommState(m_handle, &dcb)) {
            if (err) *err = "SetCommState failed for baud " + std::to_string(baud);
            return false;
        }
        m_dtrState = false;
        m_rtsState = false;
        return true;
#else
        speed_t spd = B115200;
        switch (baud) {
            case 115200: spd = B115200; break;
            case 230400: spd = B230400; break;
#ifdef B460800
            case 460800: spd = B460800; break;
#endif
#ifdef B500000
            case 500000: spd = B500000; break;
#endif
#ifdef B576000
            case 576000: spd = B576000; break;
#endif
#ifdef B921600
            case 921600: spd = B921600; break;
#endif
            default:
                if (err) *err = "Unsupported POSIX baudrate: " + std::to_string(baud);
                return false;
        }
        struct termios tio{};
        if (tcgetattr(m_fd, &tio) != 0) {
            if (err) *err = "tcgetattr failed";
            return false;
        }
        cfmakeraw(&tio);
        tio.c_cflag |= (CS8 | CLOCAL | CREAD);
        tio.c_cflag &= ~CRTSCTS;
        tio.c_cc[VMIN] = 0;
        tio.c_cc[VTIME] = 1;
        cfsetispeed(&tio, spd);
        cfsetospeed(&tio, spd);
        if (tcsetattr(m_fd, TCSANOW, &tio) != 0) {
            if (err) *err = "tcsetattr failed for baud " + std::to_string(baud);
            return false;
        }
        return true;
#endif
    }

    void flushInput() {
#ifdef _WIN32
        DWORD commErr = 0;
        ClearCommError(m_handle, &commErr, nullptr);
        PurgeComm(m_handle, PURGE_RXCLEAR | PURGE_TXCLEAR | PURGE_RXABORT | PURGE_TXABORT);
#else
        tcflush(m_fd, TCIFLUSH);
#endif
    }

    void setDtr(bool dtr) {
#ifdef _WIN32
        m_dtrState = dtr;
        EscapeCommFunction(m_handle, dtr ? SETDTR : CLRDTR);
#else
        int status = 0;
        if (ioctl(m_fd, TIOCMGET, &status) == 0) {
            if (dtr) status |= TIOCM_DTR; else status &= ~TIOCM_DTR;
            ioctl(m_fd, TIOCMSET, &status);
        }
#endif
    }

    void setRts(bool rts) {
#ifdef _WIN32
        EscapeCommFunction(m_handle, rts ? SETRTS : CLRRTS);
        // Windows usbser.sys only flushes SET_CONTROL_LINE_STATE when DTR is also written.
        EscapeCommFunction(m_handle, m_dtrState ? SETDTR : CLRDTR);
#else
        int status = 0;
        if (ioctl(m_fd, TIOCMGET, &status) == 0) {
            if (rts) status |= TIOCM_RTS; else status &= ~TIOCM_RTS;
            ioctl(m_fd, TIOCMSET, &status);
        }
#endif
    }

#ifndef _WIN32
    void setDtrRts(bool dtr, bool rts) {
        int status = 0;
        if (ioctl(m_fd, TIOCMGET, &status) == 0) {
            if (dtr) status |= TIOCM_DTR; else status &= ~TIOCM_DTR;
            if (rts) status |= TIOCM_RTS; else status &= ~TIOCM_RTS;
            ioctl(m_fd, TIOCMSET, &status);
        }
    }
#endif

    bool writeAll(const uint8_t* data, size_t len) {
        size_t sent = 0;
        while (sent < len) {
#ifdef _WIN32
            DWORD chunk = 0;
            if (!WriteFile(m_handle, data + sent, static_cast<DWORD>(len - sent), &chunk, nullptr) || chunk == 0) {
                DWORD commErr = 0;
                ClearCommError(m_handle, &commErr, nullptr);
                return false;
            }
            sent += static_cast<size_t>(chunk);
#else
            const ssize_t n = ::write(m_fd, data + sent, len - sent);
            if (n < 0) {
                if (errno == EINTR || errno == EAGAIN) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }
                return false;
            }
            sent += static_cast<size_t>(n);
#endif
        }
#ifndef _WIN32
        tcdrain(m_fd);
#endif
        return true;
    }

    std::string drainBootTextBrief() {
        std::string out;
        uint8_t buf[512];
#ifdef _WIN32
        COMSTAT stat{};
        DWORD commErr = 0;
        if (ClearCommError(m_handle, &commErr, &stat) && stat.cbInQue > 0) {
            const DWORD want = std::min<DWORD>(stat.cbInQue, static_cast<DWORD>(sizeof(buf)));
            DWORD got = 0;
            if (ReadFile(m_handle, buf, want, &got, nullptr) && got > 0) {
                out.assign(reinterpret_cast<const char*>(buf), reinterpret_cast<const char*>(buf) + got);
            }
        }
#else
        struct pollfd pfd{m_fd, POLLIN, 0};
        if (poll(&pfd, 1, 20) > 0 && (pfd.revents & POLLIN)) {
            const ssize_t r = ::read(m_fd, buf, sizeof(buf));
            if (r > 0) {
                out.assign(reinterpret_cast<const char*>(buf), reinterpret_cast<const char*>(buf) + r);
            }
        }
#endif
        return out;
    }

    bool readSlipFrame(std::vector<uint8_t>& outFrame, int timeoutMs) {
        outFrame.clear();
        bool inFrame = false;
        bool inEsc = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

        while (std::chrono::steady_clock::now() < deadline) {
            uint8_t buf[256];
            int nRead = 0;
#ifdef _WIN32
            DWORD got = 0;
            if (ReadFile(m_handle, buf, sizeof(buf), &got, nullptr) && got > 0) {
                nRead = static_cast<int>(got);
            }
#else
            struct pollfd pfd{m_fd, POLLIN, 0};
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now()).count();
            const int waitMs = static_cast<int>(std::min<long long>(std::max<long long>(rem, 1), 50));
            if (poll(&pfd, 1, waitMs) > 0 && (pfd.revents & POLLIN)) {
                const ssize_t r = ::read(m_fd, buf, sizeof(buf));
                if (r > 0) {
                    nRead = static_cast<int>(r);
                }
            }
#endif
            for (int i = 0; i < nRead; i++) {
                const uint8_t b = buf[i];
                if (!inFrame) {
                    if (b == ESP_ROM_FLASHER::SLIP_END) {
                        inFrame = true;
                        inEsc = false;
                        outFrame.clear();
                    }
                    continue;
                }
                if (b == ESP_ROM_FLASHER::SLIP_END) {
                    if (!outFrame.empty()) {
                        return true;
                    }
                    inEsc = false;
                    continue;
                }
                if (inEsc) {
                    inEsc = false;
                    if (b == ESP_ROM_FLASHER::SLIP_ESC_END) {
                        outFrame.push_back(ESP_ROM_FLASHER::SLIP_END);
                    } else if (b == ESP_ROM_FLASHER::SLIP_ESC_ESC) {
                        outFrame.push_back(ESP_ROM_FLASHER::SLIP_ESC);
                    } else {
                        outFrame.push_back(b);
                    }
                } else if (b == ESP_ROM_FLASHER::SLIP_ESC) {
                    inEsc = true;
                } else {
                    outFrame.push_back(b);
                }
            }
        }
        return false;
    }

    bool executeCommand(uint8_t op,
                        const std::vector<uint8_t>& payload,
                        uint32_t checksum,
                        int timeoutMs,
                        ESP_ROM_RESPONSE* outResp,
                        int drainExtraReplies = 0) {
        const auto frame = ESP_ROM_FLASHER::buildCommandFrame(
            op, payload.empty() ? nullptr : payload.data(), payload.size(), checksum);
        if (!writeAll(frame.data(), frame.size())) {
            return false;
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        std::vector<uint8_t> slipBuf;
        bool matched = false;
        while (std::chrono::steady_clock::now() < deadline) {
            const auto rem = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now()).count());
            if (!readSlipFrame(slipBuf, std::max(rem, 1))) {
                break;
            }
            ESP_ROM_RESPONSE parsed{};
            if (ESP_ROM_FLASHER::parseResponseFrame(slipBuf.data(), slipBuf.size(), &parsed) &&
                parsed.op == op) {
                if (outResp) {
                    *outResp = parsed;
                }
                matched = parsed.ok;
                break;
            }
        }

        if (matched) {
            for (int i = 0; i < drainExtraReplies; i++) {
                if (!readSlipFrame(slipBuf, 60)) {
                    break;
                }
            }
        }
        return matched;
    }

    void resetBootloaderClassic(int bootDelayMs) {
#ifdef _WIN32
        setDtr(false); // IO0=HIGH
        setRts(true);  // EN=LOW, chip in reset
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        setDtr(true);  // IO0=LOW
        setRts(false); // EN=HIGH, chip out of reset
        std::this_thread::sleep_for(std::chrono::milliseconds(bootDelayMs));
        setDtr(false); // IO0=HIGH, done
#else
        setDtrRts(false, false);
        setDtrRts(true, true);
        setDtrRts(false, true); // IO0=HIGH, EN=LOW (reset)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        setDtrRts(true, false); // IO0=LOW, EN=HIGH (download boot)
        std::this_thread::sleep_for(std::chrono::milliseconds(bootDelayMs));
        setDtrRts(false, false);
        setDtr(false);
#endif
    }

    void resetBootloaderUsbJtag() {
        setRts(false);
        setDtr(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        setDtr(true);
        setRts(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        setRts(true);
        setDtr(false);
        setRts(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        setDtr(false);
        setRts(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    void hardReset() {
        setRts(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        setRts(false);
    }

private:
#ifdef _WIN32
    HANDLE m_handle = INVALID_HANDLE_VALUE;
    bool m_dtrState = false;
#else
    int m_fd = -1;
#endif
};

enum class RESET_MODE {
    NONE,
    CLASSIC_SHORT,
    CLASSIC_LONG,
    USB_JTAG,
};

bool containsAsciiInsensitive(const std::string& haystack, const char* needle) {
    if (!needle || !needle[0]) return false;
    const size_t nLen = std::strlen(needle);
    if (haystack.size() < nLen) return false;
    for (size_t i = 0; i <= haystack.size() - nLen; i++) {
        bool match = true;
        for (size_t j = 0; j < nLen; j++) {
            const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(haystack[i + j])));
            const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(needle[j])));
            if (a != b) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

bool trySyncRom(SERIAL_PORT_LINK& link,
                bool noReset,
                const std::string& deviceName,
                std::string* outDiag) {
    const auto syncPayload = ESP_ROM_FLASHER::buildSyncPayload();
    const bool preferUsbJtag =
        containsAsciiInsensitive(deviceName, "usbser") ||
        containsAsciiInsensitive(deviceName, "ttyacm");

    static constexpr RESET_MODE STRAT_NONE[] = {RESET_MODE::NONE};
    static constexpr RESET_MODE STRAT_USB_JTAG[] = {
        RESET_MODE::NONE,
        RESET_MODE::USB_JTAG,
        RESET_MODE::CLASSIC_SHORT,
        RESET_MODE::USB_JTAG,
        RESET_MODE::CLASSIC_LONG,
    };
    static constexpr RESET_MODE STRAT_CLASSIC[] = {
        RESET_MODE::NONE,
        RESET_MODE::CLASSIC_SHORT,
        RESET_MODE::CLASSIC_LONG,
        RESET_MODE::USB_JTAG,
        RESET_MODE::CLASSIC_SHORT,
        RESET_MODE::USB_JTAG,
    };

    const RESET_MODE* strategies = nullptr;
    size_t strategyCount = 0;
    if (noReset) {
        strategies = STRAT_NONE;
        strategyCount = sizeof(STRAT_NONE) / sizeof(STRAT_NONE[0]);
    } else if (preferUsbJtag) {
        strategies = STRAT_USB_JTAG;
        strategyCount = sizeof(STRAT_USB_JTAG) / sizeof(STRAT_USB_JTAG[0]);
    } else {
        strategies = STRAT_CLASSIC;
        strategyCount = sizeof(STRAT_CLASSIC) / sizeof(STRAT_CLASSIC[0]);
    }

    bool sawBootLog = false;
    bool sawWrongBootMode = false;
    std::string lastBootLine;

    for (size_t sIdx = 0; sIdx < strategyCount; sIdx++) {
        const RESET_MODE strat = strategies[sIdx];
        link.flushInput();
        switch (strat) {
            case RESET_MODE::NONE:
                break;
            case RESET_MODE::CLASSIC_SHORT:
                link.resetBootloaderClassic(50);
                break;
            case RESET_MODE::CLASSIC_LONG:
                link.resetBootloaderClassic(550);
                break;
            case RESET_MODE::USB_JTAG:
                link.resetBootloaderUsbJtag();
                break;
        }

        const std::string bootBanner = link.drainBootTextBrief();
        if (!bootBanner.empty()) {
            const size_t pos = bootBanner.find("boot:0x");
            if (pos != std::string::npos) {
                sawBootLog = true;
                const size_t eol = bootBanner.find_first_of("\r\n", pos);
                lastBootLine = bootBanner.substr(pos, eol == std::string::npos ? 48 : std::min<size_t>(eol - pos, 64));
                if (bootBanner.find("waiting for download") == std::string::npos) {
                    sawWrongBootMode = true;
                }
            }
        }

        const int syncTries = (strat == RESET_MODE::NONE && !noReset) ? 2 : 5;
        for (int i = 0; i < syncTries; i++) {
            link.flushInput();
            ESP_ROM_RESPONSE resp{};
            if (link.executeCommand(ESP_ROM_FLASHER::CMD_SYNC, syncPayload, 0, 150, &resp, 7)) {
                std::printf("\n");
                std::fflush(stdout);
                return true;
            }
            std::printf(".");
            std::fflush(stdout);
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }
    }

    std::printf("\n");
    std::fflush(stdout);
    if (outDiag) {
        if (sawBootLog && sawWrongBootMode) {
            *outDiag = "Wrong boot mode (" + lastBootLine + "); hold BOOT, tap RST, and retry.";
        } else if (sawBootLog) {
            *outDiag = "Download mode banner detected (" + lastBootLine + ") without SYNC reply; check cable/TX.";
        } else {
            *outDiag = "No ROM bootloader SYNC response (hold BOOT, tap RST, and retry or pass --no-reset).";
        }
    }
    return false;
}

} // namespace

int ESP_ROM_FLASHER::scoreSerialDeviceName(const std::string& deviceName) {
    if (containsAsciiInsensitive(deviceName, "bthmodem") ||
        containsAsciiInsensitive(deviceName, "bluetooth")) {
        return -100;
    }
    if (containsAsciiInsensitive(deviceName, "silabser") ||
        containsAsciiInsensitive(deviceName, "slabvcp") ||
        containsAsciiInsensitive(deviceName, "vcp") ||
        containsAsciiInsensitive(deviceName, "cp210") ||
        containsAsciiInsensitive(deviceName, "ttyusb")) {
        return 100;
    }
    if (containsAsciiInsensitive(deviceName, "usbser") ||
        containsAsciiInsensitive(deviceName, "ttyacm")) {
        return 90;
    }
    if (containsAsciiInsensitive(deviceName, "ch34") ||
        containsAsciiInsensitive(deviceName, "ftdibus") ||
        containsAsciiInsensitive(deviceName, "prolific") ||
        containsAsciiInsensitive(deviceName, "serialcdc")) {
        return 80;
    }
    if (containsAsciiInsensitive(deviceName, "\\device\\serial")) {
        return 10;
    }
    return 40;
}

std::vector<SERIAL_PORT_CANDIDATE> ESP_ROM_FLASHER::rankSerialCandidates(const std::vector<SERIAL_PORT_CANDIDATE>& raw) {
    std::vector<SERIAL_PORT_CANDIDATE> out;
    for (const auto& item : raw) {
        if (item.port.empty()) continue;
        SERIAL_PORT_CANDIDATE c = item;
        c.score = scoreSerialDeviceName(c.deviceName.empty() ? c.port : c.deviceName);
        if (c.score < 0) {
            continue;
        }
        out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const SERIAL_PORT_CANDIDATE& a, const SERIAL_PORT_CANDIDATE& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.port < b.port;
    });
    return out;
}

std::vector<SERIAL_PORT_CANDIDATE> ESP_ROM_FLASHER::detectCandidatePorts() {
    std::vector<SERIAL_PORT_CANDIDATE> raw;
#ifdef _WIN32
    HKEY key = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        char valName[256];
        BYTE data[256];
        for (DWORD idx = 0;; idx++) {
            DWORD valLen = sizeof(valName);
            DWORD dataLen = sizeof(data);
            DWORD type = 0;
            const LONG rc = RegEnumValueA(key, idx, valName, &valLen, nullptr, &type, data, &dataLen);
            if (rc != ERROR_SUCCESS) {
                break;
            }
            if (type == REG_SZ && dataLen > 1) {
                data[sizeof(data) - 1] = '\0';
                SERIAL_PORT_CANDIDATE cand;
                cand.deviceName = std::string(valName, valLen);
                cand.port = std::string(reinterpret_cast<const char*>(data));
                raw.push_back(cand);
            }
        }
        RegCloseKey(key);
    }
#else
    static constexpr const char* PREFIXES[] = {"ttyUSB", "ttyACM"};
    for (const char* prefix : PREFIXES) {
        DIR* dir = opendir("/dev");
        if (!dir) {
            continue;
        }
        const size_t pLen = std::strlen(prefix);
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (std::strncmp(ent->d_name, prefix, pLen) == 0) {
                SERIAL_PORT_CANDIDATE cand;
                cand.port = std::string("/dev/") + ent->d_name;
                cand.deviceName = cand.port;
                raw.push_back(cand);
            }
        }
        closedir(dir);
    }
#endif
    return rankSerialCandidates(raw);
}

std::string ESP_ROM_FLASHER::detectDefaultPort() {
    const auto candidates = detectCandidatePorts();
    return candidates.empty() ? std::string("") : candidates.front().port;
}

bool ESP_ROM_FLASHER::flashMergedBinary(const ESP_FLASH_OPTIONS& opts, std::string* outError) {
    auto fail = [&](const std::string& msg) -> bool {
        if (outError) {
            *outError = msg;
        }
        std::fprintf(stderr, "[OPTIFI-FLASH] ERROR: %s\n", msg.c_str());
        return false;
    };

    const bool autoMode = opts.port.empty() || opts.port == "auto";
    std::vector<SERIAL_PORT_CANDIDATE> candidates;
    if (autoMode) {
        candidates = detectCandidatePorts();
        if (candidates.empty()) {
            return fail("No ESP32-S3 USB serial bootloader port detected (Bluetooth COM ports skipped). Pass --port COMx or /dev/ttyUSB0.");
        }
    } else {
        candidates.push_back({opts.port, opts.port, 100});
    }

    std::vector<uint8_t> image;
    if (!opts.verifySyncOnly) {
        if (opts.binPath.empty()) {
            return fail("Missing firmware binary path.");
        }
        FILE* f = std::fopen(opts.binPath.c_str(), "rb");
        if (!f) {
            return fail("Cannot open firmware binary '" + opts.binPath + "'.");
        }
        std::fseek(f, 0, SEEK_END);
        const long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz <= 0) {
            std::fclose(f);
            return fail("Firmware binary '" + opts.binPath + "' is empty.");
        }
        image.resize(static_cast<size_t>(sz));
        const size_t got = std::fread(image.data(), 1, image.size(), f);
        std::fclose(f);
        if (got != image.size()) {
            return fail("Failed to read complete firmware binary.");
        }
        while ((image.size() % 4U) != 0U) {
            image.push_back(0xFF);
        }
    }

    SERIAL_PORT_LINK link;
    std::string activePort;
    std::string lastAttemptErr;

    for (const auto& cand : candidates) {
        std::string err;
        if (!link.openPort(cand.port, INITIAL_BAUD, &err)) {
            std::fprintf(stderr, "[OPTIFI-FLASH] Skipping %s (%s): %s\n",
                         cand.port.c_str(),
                         cand.deviceName.c_str(),
                         err.c_str());
            lastAttemptErr = err;
            continue;
        }

        std::printf("[OPTIFI-FLASH] Connecting to ESP32-S3 ROM bootloader on %s (%s)",
                    cand.port.c_str(),
                    cand.deviceName.c_str());
        std::fflush(stdout);

        std::string syncDiag;
        if (trySyncRom(link, opts.noReset, cand.deviceName, &syncDiag)) {
            activePort = cand.port;
            break;
        }
        lastAttemptErr = cand.port + ": " + syncDiag;
        link.closePort();
    }

    if (activePort.empty()) {
        return fail(lastAttemptErr.empty()
                        ? "Timed out waiting for ESP32-S3 ROM bootloader SYNC."
                        : lastAttemptErr);
    }
    std::printf("[OPTIFI-FLASH] Bootloader SYNC OK on %s.\n", activePort.c_str());

    if (opts.verifySyncOnly) {
        return true;
    }

    ESP_ROM_RESPONSE resp{};
    if (!link.executeCommand(CMD_SPI_ATTACH, buildSpiAttachPayload(), 0, 1500, &resp)) {
        return fail("ROM SPI_ATTACH failed.");
    }
    if (!link.executeCommand(CMD_SPI_SET_PARAMS, buildSpiSetParamsPayload(DEFAULT_SPI_FLASH_BYTES), 0, 1500, &resp)) {
        return fail("ROM SPI_SET_PARAMS failed.");
    }

    uint32_t activeBaud = INITIAL_BAUD;
    if (opts.baud > INITIAL_BAUD) {
        if (link.executeCommand(CMD_CHANGE_BAUDRATE, buildChangeBaudPayload(opts.baud, 0), 0, 1000, &resp)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            std::string baudErr;
            if (link.setBaud(opts.baud, &baudErr)) {
                link.flushInput();
                if (trySyncRom(link, true, activePort, nullptr)) {
                    activeBaud = opts.baud;
                    std::printf("[OPTIFI-FLASH] Switched ROM UART baud -> %u\n", activeBaud);
                } else {
                    link.setBaud(INITIAL_BAUD);
                    trySyncRom(link, true, activePort, nullptr);
                }
            }
        }
    }

    const uint32_t numBlocks = static_cast<uint32_t>((image.size() + FLASH_WRITE_SIZE - 1U) / FLASH_WRITE_SIZE);
    std::printf("[OPTIFI-FLASH] Erasing & writing %zu bytes (%u blocks @ %u baud) to 0x%x...\n",
                image.size(),
                numBlocks,
                activeBaud,
                opts.offset);
    std::fflush(stdout);

    if (!link.executeCommand(
            CMD_FLASH_BEGIN,
            buildFlashBeginPayload(static_cast<uint32_t>(image.size()), numBlocks, FLASH_WRITE_SIZE, opts.offset),
            0,
            25000,
            &resp)) {
        return fail("ROM FLASH_BEGIN failed (erase timeout or write protected).");
    }

    int lastPct = -1;
    std::vector<uint8_t> block(FLASH_WRITE_SIZE, 0xFF);
    for (uint32_t seq = 0; seq < numBlocks; seq++) {
        const size_t start = static_cast<size_t>(seq) * FLASH_WRITE_SIZE;
        const size_t avail = std::min<size_t>(FLASH_WRITE_SIZE, image.size() - start);
        std::fill(block.begin(), block.end(), 0xFF);
        std::memcpy(block.data(), image.data() + start, avail);

        const uint32_t chk = computeChecksum(block.data(), block.size());
        const auto payload = buildFlashDataPayload(block.data(), block.size(), seq);
        bool wrote = false;
        for (int attempt = 0; attempt < 3; attempt++) {
            if (link.executeCommand(CMD_FLASH_DATA, payload, chk, 5000, &resp)) {
                wrote = true;
                break;
            }
        }
        if (!wrote) {
            return fail("ROM FLASH_DATA failed at block " + std::to_string(seq) + ".");
        }

        const int pct = static_cast<int>(((seq + 1U) * 100U) / numBlocks);
        if (pct != lastPct && (pct % 10 == 0 || pct == 100)) {
            std::printf("[OPTIFI-FLASH] Progress: %3d%% (%u/%u)\n", pct, seq + 1U, numBlocks);
            std::fflush(stdout);
            lastPct = pct;
        }
    }

    (void)link.executeCommand(CMD_FLASH_END, buildFlashEndPayload(true), 0, 1500, &resp);
    link.hardReset();
    std::printf("[OPTIFI-FLASH] Flash complete. ESP32-S3 booting OptiFi firmware.\n");
    return true;
}
