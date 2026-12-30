// Brightness of external monitors (#737): a desktop has no backlight device, so Android's brightness goes to
// the monitors themselves over DDC/CI (VCP feature 0x10, luminance), on the DDC bus of each connector's cable.
//
// Every connected external monitor gets the same level (HDMI, DisplayPort, DVI and VGA connectors; never the
// PC's own panel): the display HAL does not say which connector holds the primary display, and with two
// monitors on a desk the slider is expected to dim both.
//
// The binder call only hands the level over; a worker thread talks to the monitors. Many monitors store
// every VCP change in their EEPROM, which wears out, so the worker debounces: it writes once the level has
// stayed the same for 250 ms, never sooner than 500 ms after the previous write, always the newest level,
// and not at all when the monitor already has that value. Dragging the slider makes one to three writes.
// A monitor that does not answer (DDC/CI off in its menu, or not supported) is left
// alone until the next hotplug, with one line in the log.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace monitors {

struct Connector {
    std::string name;  // card0-HDMI-A-1
    std::string bus;   // /dev/i2c-5
};

// The connected external monitors under drmRoot (/sys/class/drm) and their DDC bus under devRoot (/dev).
std::vector<Connector> findExternalMonitors(const std::string& drmRoot, const std::string& devRoot);

// Android's level (1-255) as a value of the monitor's luminance range (0-maximum).
int scaleToMonitor(int level, int maximum);

// A kernel uevent (ACTION@DEVPATH, then NUL-separated KEY=VALUE fields) for a display plugged or unplugged.
bool isDrmHotplug(const char* message, size_t length);

// The value to write for Android's level, or nothing when the monitor already has it (lastSent: the value
// last written, or read from the monitor; -1 when unknown).
std::optional<int> nextVcpValue(int level, int maximum, int lastSent);

// Hands levels to send() on its own thread once they have been stable for settle, at most once per
// interval, only the newest one.
class Debouncer {
public:
    Debouncer(std::chrono::milliseconds settle, std::chrono::milliseconds interval,
              std::function<void(int)> send);

    void push(int level);
    // The thread's loop; never returns.
    void run();

private:
    const std::chrono::milliseconds settle_;
    const std::chrono::milliseconds interval_;
    const std::function<void(int)> send_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<int> pending_;
    unsigned pushes_ = 0;
    std::chrono::steady_clock::time_point lastSend_;
};

class MonitorBrightness {
public:
    MonitorBrightness(std::string drmRoot = "/sys/class/drm", std::string devRoot = "/dev");

    // Starts the worker and the hotplug listener; the object lives as long as the HAL.
    void start();
    // Android's level, 0-255. Returns at once.
    void set(int level);

private:
    struct Monitor {
        std::string bus;
        int maximum = 0;
        int lastSent = -1;
        bool failed = false;
    };

    void runHotplugListener();
    void apply(int level);
    void applyTo(const Connector& connector, Monitor& monitor, int level);

    const std::string drmRoot_;
    const std::string devRoot_;

    Debouncer debouncer_;
    std::mutex mutex_;
    std::optional<int> lastRequested_;

    // Bumped on every display hotplug; the worker then forgets what it knew about the monitors.
    std::atomic<unsigned> hotplugs_{0};
    unsigned seenHotplugs_ = 0;
    std::map<std::string, Monitor> monitors_;  // by connector name, worker thread only
};

}  // namespace monitors
