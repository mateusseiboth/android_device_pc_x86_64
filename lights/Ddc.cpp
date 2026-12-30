#include "Ddc.h"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <thread>

namespace ddc {

namespace {

constexpr uint16_t kMonitorAddress = 0x37;
// The host's source address in every request, and the monitor's in its replies.
constexpr uint8_t kHostAddress = 0x51;
constexpr uint8_t kMonitorSource = 0x6e;
// The checksum starts from the destination's 8-bit address: 0x6e for a request; for a reply, DDC/CI
// counts the host as 0x50 (ddcutil does the same).
constexpr uint8_t kRequestSeed = 0x6e;
constexpr uint8_t kReplySeed = 0x50;
constexpr uint8_t kLengthFlag = 0x80;

constexpr uint8_t kGetVcpRequest = 0x01;
constexpr uint8_t kGetVcpReply = 0x02;
constexpr uint8_t kSetVcpRequest = 0x03;
constexpr size_t kGetVcpReplyLength = 11;

// DDC/CI: 40 ms at least between a request and reading its reply, 50 ms after a message before the next one.
constexpr std::chrono::milliseconds kReplyDelay(40);
constexpr std::chrono::milliseconds kMessageGap(50);
constexpr int kAttempts = 4;

uint8_t checksum(uint8_t seed, const uint8_t* data, size_t length) {
    uint8_t sum = seed;
    for (size_t i = 0; i < length; ++i) sum ^= data[i];
    return sum;
}

void pause(std::chrono::milliseconds delay) {
    std::this_thread::sleep_for(delay);
}

}  // namespace

std::array<uint8_t, 5> buildGetVcp(uint8_t code) {
    std::array<uint8_t, 5> message = {kHostAddress, kLengthFlag | 2, kGetVcpRequest, code, 0};
    message[4] = checksum(kRequestSeed, message.data(), 4);
    return message;
}

std::array<uint8_t, 7> buildSetVcp(uint8_t code, uint16_t value) {
    std::array<uint8_t, 7> message = {kHostAddress,
                                      kLengthFlag | 4,
                                      kSetVcpRequest,
                                      code,
                                      static_cast<uint8_t>(value >> 8),
                                      static_cast<uint8_t>(value & 0xff),
                                      0};
    message[6] = checksum(kRequestSeed, message.data(), 6);
    return message;
}

// The reply: source, length (8), opcode 0x02, result (0 or 1 for unsupported), the feature code, its
// type, the maximum and the current value (high byte first), checksum. A monitor that has nothing ready
// sends the null message instead: source, length 0, checksum.
ReplyError parseGetVcpReply(const uint8_t* reply, size_t length, uint8_t code, VcpValue* value) {
    if (length < 3 || reply[0] != kMonitorSource) return ReplyError::kMalformed;
    const size_t payload = reply[1] & ~kLengthFlag;
    if ((reply[1] & kLengthFlag) == 0 || 2 + payload + 1 > length) return ReplyError::kMalformed;
    if (checksum(kReplySeed, reply, 2 + payload) != reply[2 + payload]) return ReplyError::kBadChecksum;
    if (payload == 0) return ReplyError::kBusy;
    if (payload != 8 || reply[2] != kGetVcpReply || reply[4] != code) return ReplyError::kMalformed;
    if (reply[3] != 0) return ReplyError::kUnsupported;
    value->maximum = static_cast<uint16_t>(reply[6] << 8 | reply[7]);
    value->current = static_cast<uint16_t>(reply[8] << 8 | reply[9]);
    return ReplyError::kNone;
}

Bus::Bus(const std::string& path) : fd_(open(path.c_str(), O_RDWR | O_CLOEXEC)) {}

Bus::~Bus() {
    if (fd_ >= 0) close(fd_);
}

// I2C_RDWR addresses each message itself: no I2C_SLAVE, so a kernel driver bound to another address
// on the same bus does not get in the way.
bool Bus::write(const uint8_t* data, size_t length) {
    i2c_msg message = {.addr = kMonitorAddress,
                       .flags = 0,
                       .len = static_cast<uint16_t>(length),
                       .buf = const_cast<uint8_t*>(data)};
    i2c_rdwr_ioctl_data transfer = {.msgs = &message, .nmsgs = 1};
    return ioctl(fd_, I2C_RDWR, &transfer) == 1;
}

bool Bus::read(uint8_t* data, size_t length) {
    i2c_msg message = {.addr = kMonitorAddress,
                       .flags = I2C_M_RD,
                       .len = static_cast<uint16_t>(length),
                       .buf = data};
    i2c_rdwr_ioctl_data transfer = {.msgs = &message, .nmsgs = 1};
    return ioctl(fd_, I2C_RDWR, &transfer) == 1;
}

std::optional<VcpValue> Bus::getVcp(uint8_t code) {
    const std::array<uint8_t, 5> request = buildGetVcp(code);
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        const bool sent = write(request.data(), request.size());
        pause(sent ? kReplyDelay : kMessageGap);
        if (!sent) continue;
        std::array<uint8_t, kGetVcpReplyLength> reply = {};
        const bool received = read(reply.data(), reply.size());
        pause(kMessageGap);
        if (!received) continue;
        VcpValue value;
        const ReplyError error = parseGetVcpReply(reply.data(), reply.size(), code, &value);
        if (error == ReplyError::kNone) return value;
        if (error == ReplyError::kUnsupported) return std::nullopt;
    }
    return std::nullopt;
}

// Set VCP Feature has no reply; a monitor that is not listening does not acknowledge its address, and
// the write fails.
bool Bus::setVcp(uint8_t code, uint16_t value) {
    const std::array<uint8_t, 7> request = buildSetVcp(code, value);
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        const bool sent = write(request.data(), request.size());
        pause(kMessageGap);
        if (sent) return true;
    }
    return false;
}

}  // namespace ddc
