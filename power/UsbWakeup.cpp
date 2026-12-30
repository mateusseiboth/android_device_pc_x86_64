#include "UsbWakeup.h"

#include <climits>
#include <cstdlib>

#include <array>
#include <string>
#include <vector>

#include <android-base/logging.h>

#include "Sysfs.h"

namespace pc::power {
namespace {

constexpr char kPciDevices[] = "/sys/bus/pci/devices";
constexpr char kUsbDevices[] = "/sys/bus/usb/devices";
constexpr char kEnabled[] = "enabled";
constexpr char kDisabled[] = "disabled";
// Hubs only carry the devices behind them: a hub's own switch says nothing about a keyboard.
constexpr char kHubClass[] = "09";
// A device on a port the firmware calls fixed is built in (a folio keyboard, a touchpad, the ASUS N-KEY
// device): it keeps the kernel's switch and never arms its controller (#681). "removable" and "unknown"
// ports count as outside ones.
constexpr char kFixedPort[] = "fixed";

// The host controllers: UHCI, OHCI, EHCI and xHCI. A USB4 host interface (0x0c0340) has no USB devices
// below it in sysfs and keeps what its driver chose.
constexpr std::array<const char*, 4> kHostControllerClasses = {"0x0c0300", "0x0c0310", "0x0c0320",
                                                              "0x0c0330"};

struct UsbDevice {
    std::string path;  // resolved sysfs path, under its controller's PCI device
    bool mayWake;      // an outside device whose own switch is on
};

std::string resolvePath(const std::string& path) {
    char resolved[PATH_MAX];
    return realpath(path.c_str(), resolved) ? std::string(resolved) : std::string();
}

bool isHostControllerClass(const std::string& pciClass) {
    for (const char* each : kHostControllerClasses) {
        if (pciClass == each) return true;
    }
    return false;
}

bool isUnder(const std::string& path, const std::string& dir) {
    return path.rfind(dir + "/", 0) == 0;
}

bool isRootHub(const std::string& entry) {
    return entry.rfind("usb", 0) == 0;
}

// Devices only ("2-2"): interfaces ("2-2:1.0") have no wakeup switch of their own, and root hubs
// ("usb2") are left to the kernel.
bool isDevice(const std::string& entry) {
    return entry.find(':') == std::string::npos && !isRootHub(entry);
}

bool mayWake(const std::string& base) {
    if (readValue(base + "/bDeviceClass") == kHubClass) return false;
    if (readValue(base + "/removable") == kFixedPort) return false;
    return readValue(base + "/power/wakeup") == kEnabled;
}

std::vector<UsbDevice> findUsbDevices() {
    std::vector<UsbDevice> devices;
    for (const std::string& entry : listDir(kUsbDevices)) {
        if (!isDevice(entry)) continue;
        const std::string base = std::string(kUsbDevices) + "/" + entry;
        const std::string path = resolvePath(base);
        if (path.empty()) continue;
        devices.push_back({path, mayWake(base)});
    }
    return devices;
}

bool hasWakingDevice(const std::string& controller, const std::vector<UsbDevice>& devices) {
    for (const UsbDevice& device : devices) {
        if (device.mayWake && isUnder(device.path, controller)) return true;
    }
    return false;
}

void setWakeup(const std::string& device, const char* state) {
    const std::string path = device + "/power/wakeup";
    if (!exists(path) || readValue(path) == state) return;
    if (writeValue(path, state)) LOG(INFO) << path << ": " << state;
}

}  // namespace

void updateUsbWakeup() {
    const std::vector<UsbDevice> devices = findUsbDevices();
    for (const std::string& entry : listDir(kPciDevices)) {
        const std::string base = std::string(kPciDevices) + "/" + entry;
        if (!isHostControllerClass(readValue(base + "/class"))) continue;
        const std::string controller = resolvePath(base);
        if (controller.empty()) continue;
        setWakeup(controller, hasWakingDevice(controller, devices) ? kEnabled : kDisabled);
    }
}

}  // namespace pc::power
