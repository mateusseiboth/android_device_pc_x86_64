#include "MonitorBrightness.h"

#include "Ddc.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>

#include <dirent.h>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>
#include <utility>

namespace monitors {

namespace {

// A level is written once it has stayed the same this long (the slider stopped)...
constexpr std::chrono::milliseconds kSettle(250);
// ...and never sooner than this after the previous write: each write may land in the monitor's EEPROM.
constexpr std::chrono::milliseconds kMinInterval(500);

// Connector types with a DDC bus to an external monitor. eDP, LVDS and DSI are the PC's own panel, whose
// brightness is the backlight's.
constexpr std::array<const char*, 7> kExternalTypes = {"HDMI-A-", "HDMI-B-", "DP-",  "DVI-D-",
                                                       "DVI-I-",  "DVI-A-",  "VGA-"};

std::vector<std::string> listDirectory(const std::string& path) {
    std::vector<std::string> names;
    DIR* dir = opendir(path.c_str());
    if (!dir) return names;
    for (dirent* e = readdir(dir); e; e = readdir(dir)) {
        if (e->d_name[0] != '.') names.emplace_back(e->d_name);
    }
    closedir(dir);
    std::sort(names.begin(), names.end());
    return names;
}

bool isI2cAdapter(const std::string& name) {
    return name.size() > 4 && name.rfind("i2c-", 0) == 0 &&
           std::all_of(name.begin() + 4, name.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// card0-HDMI-A-1 -> HDMI-A-1
std::optional<std::string> connectorType(const std::string& name) {
    if (name.rfind("card", 0) != 0) return std::nullopt;
    const size_t dash = name.find('-');
    if (dash == std::string::npos) return std::nullopt;
    return name.substr(dash + 1);
}

bool isExternal(const std::string& type) {
    return std::any_of(kExternalTypes.begin(), kExternalTypes.end(),
                       [&](const char* prefix) { return type.rfind(prefix, 0) == 0; });
}

// The connector's ddc link names its bus: the GPU's DDC lines for HDMI, DVI and VGA, the AUX channel's
// I2C adapter for DisplayPort on most drivers. A DisplayPort connector without the link still has that
// adapter as a child (i2c-N inside the connector's folder).
std::optional<std::string> findBus(const std::string& connector) {
    std::string target;
    if (android::base::Readlink(connector + "/ddc", &target)) {
        const std::string adapter = android::base::Basename(target);
        if (isI2cAdapter(adapter)) return adapter;
    }
    for (const std::string& child : listDirectory(connector)) {
        if (isI2cAdapter(child)) return child;
    }
    return std::nullopt;
}

std::string readValue(const std::string& path) {
    std::string text;
    android::base::ReadFileToString(path, &text);
    return android::base::Trim(text);
}

}  // namespace

std::vector<Connector> findExternalMonitors(const std::string& drmRoot, const std::string& devRoot) {
    std::vector<Connector> found;
    for (const std::string& name : listDirectory(drmRoot)) {
        const std::optional<std::string> type = connectorType(name);
        if (!type || !isExternal(*type)) continue;
        const std::string path = drmRoot + "/" + name;
        if (readValue(path + "/status") != "connected") continue;
        const std::optional<std::string> bus = findBus(path);
        if (bus) found.push_back({.name = name, .bus = devRoot + "/" + *bus});
    }
    return found;
}

int scaleToMonitor(int level, int maximum) {
    return std::clamp((level * maximum + 127) / 255, 0, maximum);
}

bool isDrmHotplug(const char* message, size_t length) {
    bool drm = false;
    bool hotplug = false;
    for (size_t at = strnlen(message, length) + 1; at < length;) {
        const std::string field(message + at, strnlen(message + at, length - at));
        at += field.size() + 1;
        drm = drm || field == "SUBSYSTEM=drm";
        hotplug = hotplug || field == "HOTPLUG=1";
    }
    return drm && hotplug;
}

std::optional<int> nextVcpValue(int level, int maximum, int lastSent) {
    const int value = scaleToMonitor(level, maximum);
    if (value == lastSent) return std::nullopt;
    return value;
}

Debouncer::Debouncer(std::chrono::milliseconds settle, std::chrono::milliseconds interval,
                     std::function<void(int)> send)
    : settle_(settle), interval_(interval), send_(std::move(send)) {}

void Debouncer::push(int level) {
    const std::lock_guard lock(mutex_);
    pending_ = level;
    ++pushes_;
    wake_.notify_one();
}

// Waits until no new level came for settle_ and interval_ has passed since the last send; any new level
// starts the wait over.
void Debouncer::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        wake_.wait(lock, [this] { return pending_.has_value(); });
        while (true) {
            const unsigned seen = pushes_;
            const auto deadline =
                    std::max(std::chrono::steady_clock::now() + settle_, lastSend_ + interval_);
            if (!wake_.wait_until(lock, deadline, [&] { return pushes_ != seen; })) break;
        }
        const int level = *pending_;
        pending_.reset();
        lastSend_ = std::chrono::steady_clock::now();
        lock.unlock();
        send_(level);
        lock.lock();
    }
}

MonitorBrightness::MonitorBrightness(std::string drmRoot, std::string devRoot)
    : drmRoot_(std::move(drmRoot)),
      devRoot_(std::move(devRoot)),
      debouncer_(kSettle, kMinInterval, [this](int level) { apply(level); }) {}

void MonitorBrightness::start() {
    std::thread([this] { debouncer_.run(); }).detach();
    std::thread([this] { runHotplugListener(); }).detach();
}

// Level 0 is the screen turning off, which the monitor already does on its own when the signal stops
// (DPMS): writing it would only leave the monitor black when it wakes, until the next level arrives.
// The first level is the one Android restores as it starts. The monitor keeps its own brightness across
// reboots, so that level is only remembered: the monitor changes when the person moves the slider.
void MonitorBrightness::set(int level) {
    if (level <= 0) return;
    const std::lock_guard lock(mutex_);
    const bool first = !lastRequested_;
    if (lastRequested_ == level) return;
    lastRequested_ = level;
    if (first) return;
    debouncer_.push(level);
}

void MonitorBrightness::runHotplugListener() {
    android::base::unique_fd fd(socket(PF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT));
    sockaddr_nl address = {};
    address.nl_family = AF_NETLINK;
    address.nl_groups = 1;  // the kernel's uevents
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        PLOG(WARNING) << "no uevent socket: a monitor without DDC/CI stays skipped after a replug";
        return;
    }
    char message[8192];
    while (true) {
        sockaddr_nl sender = {};
        socklen_t senderLength = sizeof(sender);
        const ssize_t length = recvfrom(fd, message, sizeof(message), 0,
                                        reinterpret_cast<sockaddr*>(&sender), &senderLength);
        // A full buffer may have dropped a hotplug: count it as one.
        if (length < 0 && errno == ENOBUFS) ++hotplugs_;
        if (length < 0) continue;
        if (sender.nl_pid != 0) continue;  // only the kernel's own messages
        if (isDrmHotplug(message, static_cast<size_t>(length))) ++hotplugs_;
    }
}

void MonitorBrightness::apply(int level) {
    const unsigned hotplugs = hotplugs_.load();
    if (hotplugs != seenHotplugs_) {
        seenHotplugs_ = hotplugs;
        monitors_.clear();
    }
    for (const Connector& connector : findExternalMonitors(drmRoot_, devRoot_)) {
        Monitor& monitor = monitors_[connector.name];
        if (monitor.bus != connector.bus) monitor = {.bus = connector.bus};
        if (!monitor.failed) applyTo(connector, monitor, level);
    }
}

void MonitorBrightness::applyTo(const Connector& connector, Monitor& monitor, int level) {
    ddc::Bus bus(connector.bus);
    if (!bus.isOpen()) {
        PLOG(WARNING) << connector.name << ": cannot open " << connector.bus;
        monitor.failed = true;
        return;
    }
    if (monitor.maximum <= 0) {
        const std::optional<ddc::VcpValue> luminance = bus.getVcp(ddc::kLuminance);
        if (!luminance || luminance->maximum == 0) {
            LOG(WARNING) << connector.name << ": no DDC/CI brightness on " << connector.bus
                         << ", skipped until the monitor is plugged again";
            monitor.failed = true;
            return;
        }
        monitor.maximum = luminance->maximum;
        monitor.lastSent = luminance->current;
        LOG(INFO) << connector.name << ": DDC/CI brightness on " << connector.bus << ", "
                  << luminance->current << " of " << luminance->maximum;
    }
    const std::optional<int> value = nextVcpValue(level, monitor.maximum, monitor.lastSent);
    if (!value) return;
    if (!bus.setVcp(ddc::kLuminance, static_cast<uint16_t>(*value))) {
        LOG(WARNING) << connector.name << ": the monitor stopped answering on " << connector.bus
                     << ", skipped until it is plugged again";
        monitor.failed = true;
        return;
    }
    monitor.lastSent = *value;
}

}  // namespace monitors
