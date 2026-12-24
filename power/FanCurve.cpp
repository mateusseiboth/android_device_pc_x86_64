#include "FanCurve.h"

#include <algorithm>
#include <array>
#include <optional>

#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>

#include "Sysfs.h"

namespace pc::power {
namespace {

constexpr char kHwmon[] = "/sys/class/hwmon";
constexpr char kCurveDriver[] = "asus_custom_fan_curve";
// MacBooks: the SMC runs the fans itself and only keeps them above fanN_min.
constexpr char kAppleDriver[] = "applesmc";
// What fanN_min held before our first write, comma separated by fan, so a HAL that died while the
// fans were raised gives the firmware's value back instead of taking ours as the original.
constexpr char kAppleMinProp[] = "vendor.pc.power.fan_min_original";
// Cool raises the floor this far from the firmware's minimum towards the fan's maximum.
constexpr int kAppleCoolPercent = 30;
constexpr int kPoints = 8;
// asus-wmi: 1 runs the custom curve, 2 puts the firmware's curve of the current profile back, 3 does the
// same and also loads that curve into the pwmN_auto_point files.
constexpr char kCustom[] = "1";
constexpr char kFirmware[] = "2";
constexpr char kFactory[] = "3";
// The least duty a fan runs at when the firmware's curve does not tell (it failed to load, or has no point
// above zero): 30%, a speed every laptop fan keeps turning at.
constexpr int kFallbackRunningDuty = 77;

// How a point of ours stands against the firmware's duty at the same temperature.
using DutyBound = int (*)(int ours, int firmware);

// The firmware's curve of the current profile is what Automatic runs. Quiet never asks more than it: on a ROG
// Flow Z13 in the saving profile (platform_profile quiet) that curve is gentler than ours, and Quiet blew harder
// than Automatic (#486). Cool never asks less.
int quieterOf(int ours, int firmware) {
    return std::min(ours, firmware);
}

int louderOf(int ours, int firmware) {
    return std::max(ours, firmware);
}

struct CurveValues {
    FanCurve curve;
    const char* name;
    // Eight points: temperature in degrees Celsius, fan duty from 0 to 255.
    std::array<int, kPoints> temps;
    std::array<int, kPoints> duty;
    DutyBound bound;
};

// Eight points as a fan's pwmN_auto_point files hold them.
struct FanPointsOf {
    std::array<int, kPoints> temps;
    std::array<int, kPoints> duty;
};

const std::array<CurveValues, 3>& curveTable() {
    static const std::array<CurveValues, 3> table = {{
            {FanCurve::kAuto, "auto", {}, {}, nullptr},
            // Quiet: fans off up to 45 degrees (where the firmware lets them stop), slow until 70, full only near
            // the limit. writeCurve() lifts every point to at least the fan's slowest running speed and keeps it
            // under the firmware's own curve.
            {FanCurve::kQuiet, "quiet", {35, 45, 55, 62, 70, 78, 86, 95}, {0, 0, 40, 64, 90, 128, 180, 255}, quieterOf},
            // Cool: fans early and fast, for long loads, never slower than the firmware's own curve.
            {FanCurve::kCool, "cool", {30, 40, 50, 58, 65, 72, 80, 90}, {50, 70, 100, 128, 160, 200, 235, 255}, louderOf},
    }};
    return table;
}

const CurveValues& valuesOf(FanCurve curve) {
    for (const CurveValues& values : curveTable()) {
        if (values.curve == curve) return values;
    }
    return curveTable()[0];
}

std::string deviceNamed(const char* driver) {
    for (const std::string& hwmon : listDir(kHwmon)) {
        const std::string dir = std::string(kHwmon) + "/" + hwmon;
        if (readValue(dir + "/name") == driver) return dir;
        // applesmc registers a bare hwmon device: its name and fanN_* files live on the platform device.
        if (readValue(dir + "/device/name") == driver) return dir + "/device";
    }
    return "";
}

std::string curveDevice() {
    return deviceNamed(kCurveDriver);
}

// fan1 is the left fan and fan2 the right one of a MacBook; every fan with a settable floor.
std::vector<std::string> appleFans(const std::string& device) {
    std::vector<std::string> found;
    for (int fan = 1; fan <= 3; fan++) {
        const std::string prefix = device + "/fan" + std::to_string(fan);
        if (exists(prefix + "_min") && exists(prefix + "_max")) found.push_back(prefix);
    }
    return found;
}

// The firmware's floor of each fan, as found before the first write of ours.
std::vector<int> appleOriginalMins(const std::vector<std::string>& fans) {
    std::vector<int> mins;
    for (const std::string& word : android::base::Split(android::base::GetProperty(kAppleMinProp, ""), ",")) {
        int value = 0;
        if (android::base::ParseInt(word, &value)) mins.push_back(value);
    }
    if (mins.size() == fans.size()) return mins;
    mins.clear();
    for (const std::string& fan : fans) {
        int value = 0;
        android::base::ParseInt(readValue(fan + "_min"), &value);
        mins.push_back(value);
    }
    std::vector<std::string> words;
    for (int value : mins) words.push_back(std::to_string(value));
    android::base::SetProperty(kAppleMinProp, android::base::Join(words, ","));
    return mins;
}

void applyAppleFans(const std::string& device, FanCurve curve) {
    const std::vector<std::string> fans = appleFans(device);
    const std::vector<int> original = appleOriginalMins(fans);
    for (size_t index = 0; index < fans.size(); index++) {
        int max = 0;
        android::base::ParseInt(readValue(fans[index] + "_max"), &max);
        const int floor = original[index];
        const int raised = floor + (max - floor) * kAppleCoolPercent / 100;
        writeValue(fans[index] + "_min", std::to_string(curve == FanCurve::kCool && max > floor ? raised : floor));
    }
}

// pwm1 is the CPU fan, pwm2 the GPU's, pwm3 a third one where the laptop has it.
std::vector<std::string> fans(const std::string& device) {
    std::vector<std::string> found;
    for (int fan = 1; fan <= 3; fan++) {
        const std::string pwm = device + "/pwm" + std::to_string(fan);
        if (exists(pwm + "_enable")) found.push_back(pwm);
    }
    return found;
}

std::string pointPrefix(const std::string& pwm, int point) {
    return pwm + "_auto_point" + std::to_string(point + 1);
}

// The firmware's own curve of this fan in the current profile; nothing when the driver cannot load it.
std::optional<FanPointsOf> readFirmwareCurve(const std::string& pwm) {
    if (!writeValue(pwm + "_enable", kFactory)) return std::nullopt;
    FanPointsOf curve;
    for (int point = 0; point < kPoints; point++) {
        const std::string prefix = pointPrefix(pwm, point);
        const bool isRead = android::base::ParseInt(readValue(prefix + "_temp"), &curve.temps[point]) &&
                            android::base::ParseInt(readValue(prefix + "_pwm"), &curve.duty[point]);
        if (!isRead) return std::nullopt;
    }
    return curve;
}

// The firmware's duty at a temperature: the last of its points the temperature has reached.
int firmwareDutyAt(const FanPointsOf& firmware, int celsius) {
    int duty = firmware.duty[0];
    for (int point = 0; point < kPoints; point++) {
        if (celsius >= firmware.temps[point]) duty = firmware.duty[point];
    }
    return duty;
}

// The slowest speed the firmware itself runs this fan at: below it the fan stalls and the EC kicks it back
// to life again and again, which is loud (#486: Quiet asked for 0 to 15% around the 49 degrees a ROG Flow
// Z13 idles at).
int runningDutyOf(const std::optional<FanPointsOf>& firmware) {
    if (!firmware) return kFallbackRunningDuty;
    int least = 0;
    for (int duty : firmware->duty) {
        if (duty > 0 && (least == 0 || duty < least)) least = duty;
    }
    // asus-wmi rounds down both ways (percent to duty when it loads the curve, duty to percent when it sends
    // ours): one more keeps the firmware's own percentage instead of one under it.
    return least > 0 ? std::min(least + 1, 255) : kFallbackRunningDuty;
}

// Our curve made safe for this fan: never between stopped and the fan's slowest running speed, and stopped
// only where the firmware's own curve stops it too, so the fan does not stop and start where it idles. Then
// bounded by the firmware's curve: Quiet never above it, Cool never below it.
FanPointsOf fitToFan(const CurveValues& values, const std::optional<FanPointsOf>& firmware) {
    const int running = runningDutyOf(firmware);
    FanPointsOf fitted{values.temps, values.duty};
    int previous = 0;
    for (int point = 0; point < kPoints; point++) {
        const int celsius = values.temps[point];
        const bool isStopped = values.duty[point] == 0 && firmware && firmwareDutyAt(*firmware, celsius) == 0;
        const int safe = isStopped ? 0 : std::max(values.duty[point], running);
        const int duty = firmware ? values.bound(safe, firmwareDutyAt(*firmware, celsius)) : safe;
        previous = std::max(previous, duty);
        fitted.duty[point] = previous;
    }
    return fitted;
}

// Whether the fitted curve asks, at each of its temperatures, what the firmware's curve asks there: ours then
// adds nothing and the firmware keeps the fan with its own curve, which it also runs between the points.
bool isFirmwareCurve(const FanPointsOf& fitted, const FanPointsOf& firmware) {
    for (int point = 0; point < kPoints; point++) {
        if (fitted.duty[point] != firmwareDutyAt(firmware, fitted.temps[point])) return false;
    }
    return true;
}

std::string pointsText(const FanPointsOf& points) {
    std::vector<std::string> pairs;
    for (int point = 0; point < kPoints; point++) {
        pairs.push_back(std::to_string(points.temps[point]) + ":" + std::to_string(points.duty[point]));
    }
    return android::base::Join(pairs, ",");
}

void writeCurve(const std::string& pwm, const CurveValues& values) {
    const std::optional<FanPointsOf> firmware = readFirmwareCurve(pwm);
    LOG(INFO) << "firmware fan curve on " << pwm << ": " << (firmware ? pointsText(*firmware) : "unreadable");
    const FanPointsOf fitted = fitToFan(values, firmware);
    if (firmware && isFirmwareCurve(fitted, *firmware)) {
        // readFirmwareCurve() left the firmware's curve running (pwmN_enable 3).
        LOG(INFO) << "fan curve " << values.name << " on " << pwm << ": the firmware's own curve";
        return;
    }
    std::vector<std::string> duties;
    for (int point = 0; point < kPoints; point++) {
        const std::string prefix = pointPrefix(pwm, point);
        writeValue(prefix + "_temp", std::to_string(fitted.temps[point]));
        writeValue(prefix + "_pwm", std::to_string(fitted.duty[point]));
        duties.push_back(std::to_string(fitted.duty[point]));
    }
    writeValue(pwm + "_enable", kCustom);
    LOG(INFO) << "fan curve " << values.name << " on " << pwm << ": " << android::base::Join(duties, ",");
}

}  // namespace

const char* fanCurveName(FanCurve curve) {
    return valuesOf(curve).name;
}

FanCurve parseFanCurve(const std::string& name) {
    for (const CurveValues& values : curveTable()) {
        if (name == values.name) return values.curve;
    }
    return FanCurve::kAuto;
}

bool hasFanCurves() {
    const std::string device = curveDevice();
    if (!device.empty() && !fans(device).empty()) return true;
    const std::string apple = deviceNamed(kAppleDriver);
    return !apple.empty() && !appleFans(apple).empty();
}

void applyFanCurve(FanCurve curve) {
    const std::string device = curveDevice();
    if (device.empty()) {
        const std::string apple = deviceNamed(kAppleDriver);
        if (!apple.empty()) applyAppleFans(apple, curve);
        return;
    }
    const CurveValues& values = valuesOf(curve);
    LOG(INFO) << "fan curve " << values.name;
    for (const std::string& pwm : fans(device)) {
        if (curve == FanCurve::kAuto) {
            writeValue(pwm + "_enable", kFirmware);
            continue;
        }
        writeCurve(pwm, values);
    }
}

}  // namespace pc::power
