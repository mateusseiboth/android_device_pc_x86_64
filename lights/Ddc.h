// DDC/CI (VESA DDC/CI 1.1, MCCS 2.2): a monitor's own controls over the I2C bus of its video cable, the way
// ddcutil and the monitor control tools of other systems reach them. The host talks to the monitor at I2C
// address 0x37; every message carries the host's source address, its length and an XOR checksum.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace ddc {

// VCP feature 0x10: the monitor's luminance (its backlight on an LCD).
constexpr uint8_t kLuminance = 0x10;

// Get VCP Feature request and Set VCP Feature, as written to address 0x37.
std::array<uint8_t, 5> buildGetVcp(uint8_t code);
std::array<uint8_t, 7> buildSetVcp(uint8_t code, uint16_t value);

struct VcpValue {
    uint16_t current = 0;
    uint16_t maximum = 0;
};

enum class ReplyError {
    kNone,
    kBadChecksum,  // corrupted on the wire: worth another try
    kBusy,         // the null message: the monitor had no answer ready yet
    kUnsupported,  // the monitor does not have this feature
    kMalformed,
};

// The 11-byte Get VCP Feature reply read back from address 0x37.
ReplyError parseGetVcpReply(const uint8_t* reply, size_t length, uint8_t code, VcpValue* value);

// One monitor's DDC bus, /dev/i2c-N. Each call retries a few times and waits the delays DDC/CI asks for
// (a monitor's microcontroller drops messages that come too close together), so a call takes 50 ms or more.
class Bus {
public:
    explicit Bus(const std::string& path);
    ~Bus();
    Bus(const Bus&) = delete;
    Bus& operator=(const Bus&) = delete;

    bool isOpen() const { return fd_ >= 0; }
    std::optional<VcpValue> getVcp(uint8_t code);
    bool setVcp(uint8_t code, uint16_t value);

private:
    bool write(const uint8_t* data, size_t length);
    bool read(uint8_t* data, size_t length);

    int fd_ = -1;
};

}  // namespace ddc
