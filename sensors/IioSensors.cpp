/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#define LOG_TAG "sensors-pc"

#include "IioSensors.h"

#include "IioBuffer.h"
#include "SensorUtil.h"

#include <android-base/file.h>
#include <android-base/parsedouble.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <log/log.h>

#include <unistd.h>

#include <chrono>
#include <thread>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace aidl::android::hardware::sensors {

namespace {

using EventPayload = Sensor::EventPayload;
using SensorInfo = Sensor::SensorInfo;

constexpr const char* kIioDevices = "/sys/bus/iio/devices";
constexpr const char* kVendor = "Linux IIO";
constexpr float kStandardGravity = 9.80665f;

std::optional<double> readNumber(const std::string& path) {
    std::string text;
    if (!::android::base::ReadFileToString(path, &text)) return std::nullopt;
    double value;
    if (!::android::base::ParseDouble(::android::base::Trim(text), &value)) return std::nullopt;
    return value;
}

std::string readName(const std::string& dir) {
    std::string name;
    ::android::base::ReadFileToString(dir + "/name", &name);
    return ::android::base::Trim(name);
}

/** One IIO channel: its value is (raw + offset) * scale, or a processed input as it is. */
struct Channel {
    std::string path;
    double scale = 1;
    double offset = 0;

    std::optional<double> readRaw() const { return readNumber(path); }

    std::optional<double> read() const {
        auto raw = readRaw();
        if (!raw) return std::nullopt;
        return (*raw + offset) * scale;
    }
};

// Enumeration only checks that a file is there: reading a HID sensor's raw value asks the sensor for a
// report, and hid-sensor-hub waits up to 5 s for it when the sensor is powered off (#128). Values are
// read once a sensor is activated.
bool hasFile(const std::string& path) {
    return access(path.c_str(), F_OK) == 0;
}

/**
 * A number of the channel (in_accel_x_scale), else of its type (in_accel_scale), else of the whole
 * device (scale, an attribute IIO shares by all channels): the ChromeOS EC's sensors (cros-ec-accel,
 * cros-ec-gyro, cros-ec-mag) have only the device's, and without it an accelerometer gave raw
 * counts, about 8350 for 1 g, and the screen never turned (#448).
 */
std::optional<double> readChannelNumber(const std::string& dir, const std::string& base,
                                        const std::string& typeBase, const std::string& what) {
    for (const std::string& path : {base + "_" + what, typeBase + "_" + what, dir + "/" + what}) {
        if (auto number = readNumber(path)) return number;
    }
    return std::nullopt;
}

/** The channel's own scale and offset first, then the type's, then the device's. */
std::optional<Channel> findChannel(const std::string& dir, const std::string& type,
                                   const std::string& axis) {
    std::string name = axis.empty() ? type : type + "_" + axis;
    std::string base = dir + "/in_" + name;
    std::string typeBase = dir + "/in_" + type;
    if (hasFile(base + "_input")) return Channel{base + "_input"};
    if (!hasFile(base + "_raw")) return std::nullopt;
    Channel channel{base + "_raw"};
    channel.scale = readChannelNumber(dir, base, typeBase, "scale").value_or(1);
    channel.offset = readChannelNumber(dir, base, typeBase, "offset").value_or(0);
    return channel;
}

/**
 * What a kernel driver does differently from the HID sensors this HAL was written for, by the start
 * of the IIO device's name.
 */
struct DriverTraits {
    // The accelerometer reads +g on the axis that points up, as Android does. A HID accelerometer
    // follows Windows' convention instead, the opposite sign, and the HAL turns it over.
    bool reportsSpecificForce = false;
    // The sensor makes no data until sampling_frequency is set, and 0 turns it off. The ChromeOS EC
    // (cros-ec-accel, cros-ec-gyro, cros-ec-mag) keeps a sensor off at 0 Hz and powered on at the
    // last rate otherwise.
    bool needsRate = false;
};

DriverTraits readDriverTraits(const std::string& iioName) {
    static const std::array<std::pair<const char*, DriverTraits>, 1> kTraits = {{
            {"cros-ec-", {true, true}},
    }};
    for (const auto& [prefix, traits] : kTraits) {
        if (::android::base::StartsWith(iioName, prefix)) return traits;
    }
    return {};
}

/**
 * Sets the rate (Hz) a sensor reports at: the type's own file (in_accel_sampling_frequency, what a
 * HID hub has) or the device's (sampling_frequency, what the ChromeOS EC has). A driver with
 * neither, or one the HAL may not write, is left alone.
 */
void writeSamplingFrequency(const std::string& dir, const std::string& type, long hertz) {
    for (const std::string& name : {"/in_" + type + "_sampling_frequency",
                                    std::string("/sampling_frequency")}) {
        if (access((dir + name).c_str(), W_OK) != 0) continue;
        ::android::base::WriteStringToFile(std::to_string(hertz), dir + name);
        return;
    }
}

std::string readDmi(const char* field) {
    std::string text;
    ::android::base::ReadFileToString(std::string("/sys/class/dmi/id/") + field, &text);
    return ::android::base::Trim(text);
}

/** A board whose firmware gives no mount matrix, or a wrong one, and the matrix it needs. */
struct BoardMount {
    const char* vendor;   // the start of /sys/class/dmi/id/sys_vendor (the hwdb's "svnChuwi*")
    const char* product;  // /sys/class/dmi/id/product_name
    Matrix mount;
    // Only the sensor of this ACPI device (BOSC0200: its IIO device sits under i2c-BOSC0200:00),
    // for a board sold with more than one kind of sensor; nullptr: every sensor of the board.
    const char* acpiId;
};

// From systemd's hwdb.d/60-sensor.hwdb, which Linux desktops follow, written the same way.
constexpr std::array<BoardMount, 5> kBoardMounts = {{
        // Lenovo Legion Go (83E1): a portrait panel shown landscape. amd_sfh gives no mount matrix;
        // two poses of #477 (landscape, and standing on its left side) agree with the hwdb's.
        {"LENOVO", "83E1", {0, 1, 0, -1, 0, 0, 0, 0, 1}, nullptr},
        // Lenovo IdeaPad Miix 510 (80U1, 80XE): the BMA222E (BOSC0200) gives no usable mount matrix
        // and the screen turned 90 degrees off in every pose; #566 set the hwdb's by property and
        // every pose came out right.
        {"LENOVO", "80U1", {0, -1, 0, -1, 0, 0, 0, 0, 1}, nullptr},
        {"LENOVO", "80XE", {0, -1, 0, -1, 0, 0, 0, 0, 1}, nullptr},
        // Gateway GWTC116-2: the display's KXCJ91008 (KIOX010A) reports x mirrored and ACPI gives no
        // mount matrix, so the screen turned left for right.
        {"GPU Company", "GWTC116-2", {-1, 0, 0, 0, 1, 0, 0, 0, 1}, nullptr},
        // Chuwi Hi13 (CWI534) with a BMA250 (BOSC0200): the matrix ACPI gives is wrong and the
        // sensor's own axes are the screen's, as the hwdb says. The Hi13 with a KXCJ9 (KIOX000A)
        // keeps the matrix its driver gives.
        {"Chuwi", "Hi13", {1, 0, 0, 0, 1, 0, 0, 0, 1}, "BOSC0200"},
}};

/** Whether the IIO device in dir belongs to the ACPI device acpiId (its path has "<acpiId>:"). */
bool isOnAcpiDevice(const std::string& dir, const char* acpiId) {
    std::error_code error;
    auto real = std::filesystem::canonical(dir, error);
    return !error && real.string().find(std::string(acpiId) + ":") != std::string::npos;
}

std::optional<Matrix> readBoardMountMatrix(const std::string& dir) {
    static const std::string vendor = readDmi("sys_vendor");
    static const std::string product = readDmi("product_name");
    for (const auto& board : kBoardMounts) {
        if (!::android::base::StartsWith(vendor, board.vendor)) continue;
        if (product != board.product) continue;
        if (board.acpiId != nullptr && !isOnAcpiDevice(dir, board.acpiId)) continue;
        ALOGI("%s: mount matrix of the %s %s", dir.c_str(), board.vendor, board.product);
        return board.mount;
    }
    return std::nullopt;
}

/**
 * The mount matrix the property sets, else the board's (kBoardMounts), else the one the driver or
 * ACPI gives, else identity. The driver's file is named for how far it is shared: the type's
 * (in_accel_mount_matrix: kxcjk-1013, mxc4005, inv_mpu6050), the direction's (in_mount_matrix:
 * bmc150-accel, bmi160, bma180, bma400) or the device's (mount_matrix: st_accel). Without
 * in_mount_matrix the BMA253 (BOSC0200) of a Dell Inspiron 5280 lost its ACPI matrix,
 * "-1, 0, 0; 0, -1, 0; 0, 0, -1", and the screen turned upside down (#718).
 */
Matrix readMountMatrix(const std::string& dir, const std::string& type) {
    if (auto matrix = readMountMatrixProperty(dir)) return *matrix;
    if (auto matrix = readBoardMountMatrix(dir)) return *matrix;
    std::string text;
    const std::array<std::string, 3> files = {"/in_" + type + "_mount_matrix", "/in_mount_matrix",
                                              "/mount_matrix"};
    for (const std::string& file : files) {
        if (!::android::base::ReadFileToString(dir + file, &text)) continue;
        if (auto matrix = parseMountMatrix(text)) return *matrix;
    }
    return kIdentity;
}

// HID sensor hubs answer each sysfs read with a report of their own: 20 reads a second is plenty
// for the screen's rotation and keeps the hub quiet.
constexpr int32_t kHubMinDelayUs = 50 * 1000;

/**
 * The three axes of a HID sensor read through its IIO buffer (IioBuffer.h): every scan holds the
 * three axes of one report, where the sysfs files ask the hub for one report per axis (#479). Until
 * the first scan comes, and when the buffer cannot be turned on, the sensor reads the sysfs files.
 */
class BufferedAxes {
  public:
    enum class Scan { kNone, kSame, kNew };

    BufferedAxes(const std::string& dir, const std::string& type)
        : mBuffer(dir, std::array<std::string, 3>{"in_" + type + "_x", "in_" + type + "_y",
                                                  "in_" + type + "_z"}) {}

    void setOn(bool on) {
        std::lock_guard<std::mutex> lock(mMutex);
        if (on == mWanted) return;
        mWanted = on;
        mHaveScan = false;
        if (on) {
            mOn = mBuffer.start();
        } else {
            mBuffer.stop();
            mOn = false;
        }
    }

    // kNew with the newest scan's raw values; kSame when no new scan came after the first (the hub
    // has nothing new, the last values stay); kNone before the first scan or with the buffer off.
    Scan read(std::array<int64_t, 3>& raw) {
        std::lock_guard<std::mutex> lock(mMutex);
        if (!mOn) return Scan::kNone;
        auto newest = mBuffer.readNewest();
        if (!newest) return mHaveScan ? Scan::kSame : Scan::kNone;
        raw = *newest;
        mHaveScan = true;
        return Scan::kNew;
    }

  private:
    // Taken by the run thread (inside mRunMutex) and by activate(), which never holds mRunMutex
    // then.
    std::mutex mMutex;
    IioBuffer mBuffer;
    bool mWanted = false;
    bool mOn = false;
    bool mHaveScan = false;
};

class IioAccelerometer : public Sensor {
  public:
    IioAccelerometer(int32_t handle, ISensorsEventCallback* callback, const std::string& iioName,
                     std::array<Channel, 3> axes, Matrix mount, std::string dir = "",
                     bool buffered = false, DriverTraits traits = {})
        : Sensor(callback),
          mAxes(std::move(axes)),
          mMount(mount),
          mDir(std::move(dir)),
          mTraits(traits) {
        if (buffered) mBuffer = std::make_unique<BufferedAxes>(mDir, "accel");
        fillInfo(mSensorInfo, handle, SensorType::ACCELEROMETER, "Accelerometer (" + iioName + ")",
                 kVendor);
        mSensorInfo.maxRange = 4 * kStandardGravity;
        mSensorInfo.resolution = static_cast<float>(mAxes[0].scale);
        mSensorInfo.minDelayUs = kHubMinDelayUs;
        mSensorInfo.flags = 0;
    }

    // The buffer goes on before the sensor does and off after it, so its first sample finds it.
    void activate(bool enable) override {
        if (enable && mBuffer) mBuffer->setOn(true);
        Sensor::activate(enable);
        if (!enable && mBuffer) mBuffer->setOn(false);
        if (!enable && mTraits.needsRate && !mDir.empty()) writeSamplingFrequency(mDir, "accel", 0);
    }

  protected:
    void readEventPayload(EventPayload& payload) override {
        std::array<float, 3> in = mLast;
        if (!readBuffer(in)) readChannels(in);
        if (mSamples++ < kLoggedSamples) {
            ALOGI("%s: accelerometer sample x=%.2f y=%.2f z=%.2f", mDir.c_str(), in[0], in[1], in[2]);
        }
        logOddMagnitude(in);
        // A HID sensor reports the gravity vector (an upright tablet reads -g on y), Android the
        // force that holds the device up (+g on y): the axes are the same, the sign is the
        // opposite. The ChromeOS EC already reports the force, so its samples keep their sign.
        const float sign = mTraits.reportsSpecificForce ? 1.0f : -1.0f;
        std::array<float, 3> out;
        for (size_t row = 0; row < 3; row++) {
            out[row] = sign * (mMount[row * 3] * in[0] + mMount[row * 3 + 1] * in[1] +
                               mMount[row * 3 + 2] * in[2]);
        }
        mLast = in;
        payload.set<EventPayload::Tag::vec3>(EventPayload::Vec3{
                .x = out[0],
                .y = out[1],
                .z = out[2],
                .status = SensorStatus::ACCURACY_HIGH,
        });
    }

    // A HID sensor hub streams reports at the rate it was given when the sensor powered on (about
    // 120 a second on a Surface Pro 7), whatever the framework asks, and every report is an
    // interrupt that keeps the package out of its deep states (#190). The driver's own
    // sampling_frequency (Hz) follows the period the listeners asked for instead. A driver without
    // that file (not a HID hub) is left alone.
    void onSamplingPeriod(int64_t samplingPeriodNs) override {
        if (mDir.empty() || samplingPeriodNs <= 0) return;
        const long hertz = std::max(1L, std::lround(1e9 / static_cast<double>(samplingPeriodNs)));
        writeSamplingFrequency(mDir, "accel", hertz);
    }

  private:
    // A device at rest reads 1 g. Outside 9.81 +- 4 m/s2 WindowOrientationListener takes it as
    // accelerating (or free falling) and proposes no rotation, so such samples go to the log with
    // what they were made from: the raw values, the scale and the way they were read. At most one
    // line every 10 s, so a hub stuck on a wrong value does not flood the log (#479).
    void logOddMagnitude(const std::array<float, 3>& in) {
        constexpr double kTolerance = 4.0;
        constexpr auto kInterval = std::chrono::seconds(10);
        const double magnitude = std::sqrt(static_cast<double>(in[0]) * in[0] +
                                           static_cast<double>(in[1]) * in[1] +
                                           static_cast<double>(in[2]) * in[2]);
        if (std::fabs(magnitude - kStandardGravity) <= kTolerance) return;
        const auto now = std::chrono::steady_clock::now();
        if (mOddLogged && now - mLastOddLog < kInterval) return;
        mOddLogged = true;
        mLastOddLog = now;
        ALOGW("%s: |a|=%.2f m/s2 outside %.2f +- %.0f: x=%.2f y=%.2f z=%.2f, raw %g %g %g, scale "
              "%g %g %g, offset %g %g %g, read from %s",
              mDir.c_str(), magnitude, kStandardGravity, kTolerance, in[0], in[1], in[2], mLastRaw[0],
              mLastRaw[1], mLastRaw[2], mAxes[0].scale, mAxes[1].scale, mAxes[2].scale,
              mAxes[0].offset, mAxes[1].offset, mAxes[2].offset, mLastSource);
    }

    void readChannels(std::array<float, 3>& in) {
        mLastSource = "sysfs";
        for (size_t i = 0; i < in.size(); i++) {
            if (auto raw = mAxes[i].readRaw()) {
                mLastRaw[i] = *raw;
                in[i] = static_cast<float>((*raw + mAxes[i].offset) * mAxes[i].scale);
            } else if (mReadFailures++ < kLoggedSamples) {
                ALOGW("%s: cannot read %s", mDir.c_str(), mAxes[i].path.c_str());
            }
        }
    }

    // The newest scan of the buffer, if it is on. Until its first scan comes, the sysfs files give the
    // values; after it, no new scan means the hub has nothing new and the last values stay.
    bool readBuffer(std::array<float, 3>& in) {
        if (!mBuffer) return false;
        std::array<int64_t, 3> raw;
        const auto scan = mBuffer->read(raw);
        if (scan == BufferedAxes::Scan::kNone) return false;
        if (scan == BufferedAxes::Scan::kSame) {
            // The last scan's values stay; the log says no new one came.
            mLastSource = "buffer (no new scan)";
            return true;
        }
        mLastSource = "buffer";
        for (size_t i = 0; i < in.size(); i++) {
            mLastRaw[i] = static_cast<double>(raw[i]);
            in[i] = static_cast<float>((mLastRaw[i] + mAxes[i].offset) * mAxes[i].scale);
        }
        return true;
    }

    std::array<Channel, 3> mAxes;
    Matrix mMount;
    std::string mDir;
    DriverTraits mTraits;
    std::array<float, 3> mLast = {0, 0, 0};
    // The first samples and read failures go to the log, so a report shows whether the hub answers.
    static constexpr int kLoggedSamples = 5;
    int mSamples = 0;
    int mReadFailures = 0;
    // What the last sample was made from, for logOddMagnitude().
    std::array<double, 3> mLastRaw = {0, 0, 0};
    const char* mLastSource = "none";
    bool mOddLogged = false;
    std::chrono::steady_clock::time_point mLastOddLog;
    std::unique_ptr<BufferedAxes> mBuffer;
};

/**
 * A sensor of three axes that reports in Android's units: the gyroscope (IIO gives rad/s, as Android
 * wants) and the magnetometer (IIO gives gauss, Android wants microtesla: 1 gauss = 100 uT). Unlike
 * gravity, nothing here changes sign: the mount matrix only turns the axes into the screen's.
 */
class IioVector3 : public Sensor {
  public:
    IioVector3(int32_t handle, ISensorsEventCallback* callback, Sensor::SensorType type,
               const std::string& label, const std::string& iioName, std::array<Channel, 3> axes,
               Matrix mount, float unitFactor, float maxRange, std::string dir = "",
               std::string iioType = "", DriverTraits traits = {}, bool buffered = false,
               int32_t minDelayUs = kHubMinDelayUs)
        : Sensor(callback),
          mAxes(std::move(axes)),
          mMount(mount),
          mUnitFactor(unitFactor),
          mDir(std::move(dir)),
          mIioType(std::move(iioType)),
          mTraits(traits) {
        if (buffered) mBuffer = std::make_unique<BufferedAxes>(mDir, mIioType);
        fillInfo(mSensorInfo, handle, type, label + " (" + iioName + ")", kVendor);
        mSensorInfo.maxRange = maxRange;
        mSensorInfo.resolution = static_cast<float>(mAxes[0].scale * unitFactor);
        mSensorInfo.minDelayUs = minDelayUs;
        mSensorInfo.flags = 0;
    }

    // As the accelerometer: the buffer goes on before the sensor and off after it. A sensor that
    // only runs at a set rate (the ChromeOS EC's) gets 0 when the last listener goes.
    void activate(bool enable) override {
        if (enable && mBuffer) mBuffer->setOn(true);
        Sensor::activate(enable);
        if (!enable && mBuffer) mBuffer->setOn(false);
        if (!enable && mTraits.needsRate && !mDir.empty()) writeSamplingFrequency(mDir, mIioType, 0);
    }

  protected:
    // The rate the listeners asked for: a HID hub streams at its own otherwise, and the ChromeOS EC
    // makes no data without one. A driver without the file, or one the HAL may not write, is left
    // alone.
    void onSamplingPeriod(int64_t samplingPeriodNs) override {
        if (mDir.empty() || samplingPeriodNs <= 0) return;
        const long hertz = std::max(1L, std::lround(1e9 / static_cast<double>(samplingPeriodNs)));
        writeSamplingFrequency(mDir, mIioType, hertz);
    }

    void readEventPayload(EventPayload& payload) override {
        std::array<float, 3> in = mLast;
        if (!readBuffer(in)) readChannels(in);
        std::array<float, 3> out;
        for (size_t row = 0; row < 3; row++) {
            out[row] = mMount[row * 3] * in[0] + mMount[row * 3 + 1] * in[1] +
                       mMount[row * 3 + 2] * in[2];
        }
        mLast = in;
        payload.set<EventPayload::Tag::vec3>(EventPayload::Vec3{
                .x = out[0],
                .y = out[1],
                .z = out[2],
                .status = SensorStatus::ACCURACY_HIGH,
        });
    }

  private:
    void readChannels(std::array<float, 3>& in) const {
        for (size_t i = 0; i < in.size(); i++) {
            if (auto value = mAxes[i].read()) in[i] = static_cast<float>(*value * mUnitFactor);
        }
    }

    // The newest scan, or the last one's values (in already holds them) when no new one came.
    bool readBuffer(std::array<float, 3>& in) {
        if (!mBuffer) return false;
        std::array<int64_t, 3> raw;
        const auto scan = mBuffer->read(raw);
        if (scan == BufferedAxes::Scan::kNone) return false;
        if (scan == BufferedAxes::Scan::kSame) return true;
        for (size_t i = 0; i < in.size(); i++) {
            in[i] = static_cast<float>((static_cast<double>(raw[i]) + mAxes[i].offset) *
                                       mAxes[i].scale * mUnitFactor);
        }
        return true;
    }

    std::array<Channel, 3> mAxes;
    Matrix mMount;
    float mUnitFactor;
    std::string mDir;
    std::string mIioType;
    DriverTraits mTraits;
    std::array<float, 3> mLast = {0, 0, 0};
    std::unique_ptr<BufferedAxes> mBuffer;
};

/**
 * The orientation as a unit quaternion, from in_rot_quaternion_raw: one file with four numbers in
 * the order x y z w, the same as Android's Vec4. The driver's scale is a power of ten for the HID
 * fixed-point value, so the numbers are normalized instead of trusted to be exactly 1.
 */
class IioRotationVector : public Sensor {
  public:
    IioRotationVector(int32_t handle, ISensorsEventCallback* callback, const std::string& iioName,
                      std::string path)
        : Sensor(callback), mPath(std::move(path)) {
        fillInfo(mSensorInfo, handle, SensorType::ROTATION_VECTOR, "Rotation Vector (" + iioName + ")",
                 kVendor);
        mSensorInfo.maxRange = 1.0f;
        mSensorInfo.resolution = 1.0f / (1 << 15);
        mSensorInfo.minDelayUs = 50 * 1000;
        mSensorInfo.flags = 0;
    }

  protected:
    void readEventPayload(EventPayload& payload) override {
        if (auto quaternion = readQuaternion()) mLast = *quaternion;
        // SensorService reads a rotation vector from data, not vec4 (vec4 is the game rotation
        // vector's): the wrong member made system_server abort (#128). data[4] is the heading
        // accuracy, which the hub does not give: -1.
        EventPayload::Data data;
        data.values = {mLast[0], mLast[1], mLast[2], mLast[3], -1.0f};
        payload.set<EventPayload::Tag::data>(data);
    }

  private:
    std::optional<std::array<float, 4>> readQuaternion() const {
        std::string text;
        if (!::android::base::ReadFileToString(mPath, &text)) return std::nullopt;
        auto words = ::android::base::Tokenize(text, " \t\n");
        if (words.size() != 4) return std::nullopt;
        std::array<float, 4> q;
        double norm = 0;
        for (size_t i = 0; i < q.size(); i++) {
            double value;
            if (!::android::base::ParseDouble(words[i], &value) || !std::isfinite(value)) {
                return std::nullopt;
            }
            q[i] = static_cast<float>(value);
            norm += value * value;
        }
        if (norm <= 0) return std::nullopt;
        for (auto& component : q) component = static_cast<float>(component / std::sqrt(norm));
        return q;
    }

    std::string mPath;
    std::array<float, 4> mLast = {0, 0, 0, 1};
};

class IioLight : public OnChangeSensor {
  public:
    IioLight(int32_t handle, ISensorsEventCallback* callback, const std::string& iioName,
             Channel channel)
        : OnChangeSensor(callback), mChannel(std::move(channel)) {
        fillInfo(mSensorInfo, handle, SensorType::LIGHT, "Light (" + iioName + ")", kVendor);
        mSensorInfo.maxRange = 100000.0f;
        mSensorInfo.resolution = 1.0f;
        mSensorInfo.minDelayUs = 200 * 1000;
        mSensorInfo.flags = static_cast<uint32_t>(SensorInfo::SENSOR_FLAG_BITS_ON_CHANGE_MODE);
    }

  protected:
    void readEventPayload(EventPayload& payload) override {
        if (auto lux = mChannel.read()) mLast = static_cast<float>(std::max(0.0, *lux));
        payload.set<EventPayload::Tag::scalar>(mLast);
    }

  private:
    Channel mChannel;
    float mLast = 0;
};

// Where a sensor hub (the ISH of Intel laptops, a Surface's hub, a ChromeOS EC's sensor hub) lists its
// sensors, before their IIO drivers have made the IIO devices.
constexpr const char* kPlatformDevices = "/sys/bus/platform/devices";
// The ISH's clients: the one the ChromeOS EC driver (cros_ec_ishtp) binds to is there as soon as the
// hub's firmware runs, before the EC driver has made its sensors.
constexpr const char* kIshtpDevices = "/sys/bus/ishtp/devices";
constexpr const char* kCrosEcIshtpClient = "{7B7154D0-56F4-4BDC-B0D8-9E7CDAE0D6A0}";

/**
 * Whether an entry of dir matches. A folder that cannot be read has none, and one that changes while
 * it is read (devices coming and going at boot) ends the walk instead of aborting the HAL: the
 * range-for's increment throws, and with exceptions off a throw is an abort.
 */
bool hasEntry(const std::string& dir,
              const std::function<bool(const std::filesystem::directory_entry&)>& match) {
    std::error_code error;
    std::filesystem::directory_iterator entry(dir, error);
    for (; !error && entry != std::filesystem::directory_iterator(); entry.increment(error)) {
        if (match(*entry)) return true;
    }
    return false;
}

std::string nameOf(const std::filesystem::directory_entry& entry) {
    return entry.path().filename().string();
}

bool isHidSensorHubUp() {
    const bool hasHubDevice = hasEntry(kPlatformDevices, [](const auto& entry) {
        const std::string name = nameOf(entry);
        for (const char* prefix : {"HID-SENSOR-", "cros-ec-accel", "cros-ec-gyro", "cros-ec-mag"}) {
            if (name.rfind(prefix, 0) == 0) return true;
        }
        return false;
    });
    return hasHubDevice || hasFile(std::string(kIshtpDevices) + "/" + kCrosEcIshtpClient);
}

// The ISH firmware of a ChromeOS laptop is not on the PC at first: pc-ish-firmware.sh downloads it and, on the
// next starts, binds it over its empty placeholder in /vendor/firmware/intel at post-fs and binds the ISH to its
// driver again (#448). The hub then boots its firmware and the EC's sensors come a few seconds later, after this
// HAL started, and the framework only reads the sensor list once: wait for them when such a file is in place.
constexpr const char* kIshFirmwareDir = "/vendor/firmware/intel";

bool hasIshFirmware() {
    return hasEntry(kIshFirmwareDir, [](const auto& entry) {
        const std::string name = nameOf(entry);
        std::error_code error;
        return ::android::base::EndsWith(name, "_ish.bin") && entry.file_size(error) > 0 && !error;
    });
}

size_t countIioDevices() {
    size_t count = 0;
    hasEntry(kIioDevices, [&count](const auto& entry) {
        if (nameOf(entry).rfind("iio:device", 0) == 0) count++;
        return false;
    });
    return count;
}

// What the wait below found, for the logs: logcat's lines from the first seconds are gone by the
// time the logs are saved, the properties are not (getprop.txt).
constexpr const char* kWaitProperty = "vendor.pc.sensors.iio_wait";

void noteWait(const char* hub, size_t count, std::chrono::steady_clock::duration took,
              const char* end) {
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(took).count();
    const std::string note = std::string(hub) + ": " + std::to_string(count) + " IIO devices, " +
                             end + " after " + std::to_string(ms) + " ms";
    ALOGI("%s", note.c_str());
    ::android::base::SetProperty(kWaitProperty, note);
}

// The HAL starts long before vendor modules such as hid-sensor-accel-3d load and bind (the #174 laptop
// had its IIO devices 0.6 s after the HAL listed none). When a HID sensor hub is there, wait for the
// IIO devices to show up and stop changing. PCs without a hub do not wait.
void waitForIioDevices() {
    constexpr auto kStep = std::chrono::milliseconds(250);
    constexpr auto kTimeout = std::chrono::seconds(10);
    // A hub whose firmware was just given to it boots it first (the ISH of a ChromeOS laptop).
    constexpr auto kIshTimeout = std::chrono::seconds(20);
    constexpr int kStableSteps = 6;
    const auto start = std::chrono::steady_clock::now();
    const bool isIshStarting = !isHidSensorHubUp() && hasIshFirmware();
    if (!isHidSensorHubUp() && !isIshStarting) return;
    const char* hub = isIshStarting ? "ISH starting" : "hub up";
    const auto deadline = start + (isIshStarting ? kIshTimeout : kTimeout);
    size_t last = 0;
    int stable = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        size_t count = countIioDevices();
        // While the ISH boots, other IIO devices of the PC can already be there and stay the same.
        const bool isHubUp = !isIshStarting || isHidSensorHubUp();
        stable = (isHubUp && count > 0 && count == last) ? stable + 1 : 0;
        if (stable >= kStableSteps) {
            noteWait(hub, count, std::chrono::steady_clock::now() - start, "settled");
            return;
        }
        last = count;
        std::this_thread::sleep_for(kStep);
    }
    noteWait(hub, countIioDevices(), std::chrono::steady_clock::now() - start,
             isHidSensorHubUp() ? "still changing" : "no hub");
}

using NextHandle = std::function<int32_t()>;
using Factory = std::function<std::shared_ptr<Sensor>(const std::string& dir, const std::string& name,
                                                      const NextHandle&, ISensorsEventCallback*)>;

/**
 * Whether the device is a HID sensor (a sensor hub: Intel ISH, AMD SFH, a Surface's), whose sysfs
 * reads each ask the hub for a report of their own, and whose buffer gets every report with all the
 * axes in it. persist.vendor.pc.sensors.iio_buffer=0 goes back to the sysfs files.
 */
bool isBufferedHidSensor(const std::string& dir) {
    if (!::android::base::GetBoolProperty("persist.vendor.pc.sensors.iio_buffer", true)) return false;
    std::error_code error;
    auto real = std::filesystem::canonical(dir, error);
    return !error && real.string().find("/HID-SENSOR-") != std::string::npos &&
           hasFile(dir + "/buffer/enable") && hasFile(dir + "/scan_elements");
}

/** Whether the channels are raw ones, which a buffer scan has; processed ones (_input) are not. */
bool areRaw(const std::array<Channel, 3>& axes) {
    return std::all_of(axes.begin(), axes.end(), [](const Channel& channel) {
        return ::android::base::EndsWith(channel.path, "_raw");
    });
}

// A factory takes a handle only for a sensor it makes, so handles stay 1, 2, 3...
std::shared_ptr<Sensor> makeAccelerometer(const std::string& dir, const std::string& name,
                                          const NextHandle& nextHandle,
                                          ISensorsEventCallback* callback) {
    auto x = findChannel(dir, "accel", "x");
    auto y = findChannel(dir, "accel", "y");
    auto z = findChannel(dir, "accel", "z");
    if (!x || !y || !z) return nullptr;
    Matrix mount = readMountMatrix(dir, "accel");
    ALOGI("%s (%s): accelerometer mount matrix [%g %g %g; %g %g %g; %g %g %g]", dir.c_str(),
          name.c_str(), mount[0], mount[1], mount[2], mount[3], mount[4], mount[5], mount[6],
          mount[7], mount[8]);
    const std::array<Channel, 3> axes{*x, *y, *z};
    return std::make_shared<IioAccelerometer>(nextHandle(), callback, name, axes, mount, dir,
                                              areRaw(axes) && isBufferedHidSensor(dir),
                                              readDriverTraits(name));
}

std::shared_ptr<Sensor> makeLight(const std::string& dir, const std::string& name,
                                  const NextHandle& nextHandle, ISensorsEventCallback* callback) {
    auto channel = findChannel(dir, "illuminance", "");
    if (!channel) return nullptr;
    return std::make_shared<IioLight>(nextHandle(), callback, name, *channel);
}

// bufferedMinDelayUs: the shortest period when the buffer gives the samples. Through sysfs every
// sample is three reports asked of the hub, so it stays at kHubMinDelayUs.
std::shared_ptr<Sensor> makeVector3(const std::string& dir, const std::string& name,
                                    const NextHandle& nextHandle, ISensorsEventCallback* callback,
                                    const std::string& type, Sensor::SensorType sensorType,
                                    const std::string& label, float unitFactor, float maxRange,
                                    int32_t bufferedMinDelayUs = kHubMinDelayUs) {
    auto x = findChannel(dir, type, "x");
    auto y = findChannel(dir, type, "y");
    auto z = findChannel(dir, type, "z");
    if (!x || !y || !z) return nullptr;
    const std::array<Channel, 3> axes{*x, *y, *z};
    const bool buffered = areRaw(axes) && isBufferedHidSensor(dir);
    return std::make_shared<IioVector3>(nextHandle(), callback, sensorType, label, name, axes,
                                        readMountMatrix(dir, type), unitFactor, maxRange, dir, type,
                                        readDriverTraits(name), buffered,
                                        buffered ? bufferedMinDelayUs : kHubMinDelayUs);
}

// rad/s both in IIO and in Android. HID gyroscopes reach 2000 degrees per second. Read through the
// buffer it goes up to 100 Hz: at 20 a gyroscope test, a game's aim or the fusion sensors move in
// steps (#479), and the hub sends reports at the listeners' rate only while one is on.
constexpr int32_t kBufferedGyroMinDelayUs = 10 * 1000;

std::shared_ptr<Sensor> makeGyroscope(const std::string& dir, const std::string& name,
                                      const NextHandle& nextHandle,
                                      ISensorsEventCallback* callback) {
    return makeVector3(dir, name, nextHandle, callback, "anglvel", Sensor::SensorType::GYROSCOPE,
                       "Gyroscope", 1.0f, 34.9f, kBufferedGyroMinDelayUs);
}

// IIO reports gauss, Android microtesla: 1 gauss = 100 uT.
std::shared_ptr<Sensor> makeMagnetometer(const std::string& dir, const std::string& name,
                                         const NextHandle& nextHandle,
                                         ISensorsEventCallback* callback) {
    return makeVector3(dir, name, nextHandle, callback, "magn", Sensor::SensorType::MAGNETIC_FIELD,
                       "Magnetometer", 100.0f, 4900.0f);
}

std::shared_ptr<Sensor> makeRotationVector(const std::string& dir, const std::string& name,
                                           const NextHandle& nextHandle,
                                           ISensorsEventCallback* callback) {
    std::string path = dir + "/in_rot_quaternion_raw";
    if (!hasFile(path)) return nullptr;
    return std::make_shared<IioRotationVector>(nextHandle(), callback, name, path);
}

// One entry per kind of sensor: a device that has its channels gets one.
const std::array<std::pair<const char*, Factory>, 5> kFactories = {{
        {"accelerometer", makeAccelerometer},
        {"gyroscope", makeGyroscope},
        {"magnetometer", makeMagnetometer},
        {"rotation vector", makeRotationVector},
        {"light", makeLight},
}};

/** The N of iio:deviceN, so that iio:device2 comes before iio:device10. */
int deviceNumber(const std::string& dir) {
    int number = 0;
    ::android::base::ParseInt(dir.substr(dir.rfind("iio:device") + 10), &number);
    return number;
}

/**
 * Where the sensor sits on a convertible with one in the lid and one in the base: 0 the display's
 * (label accel-display, location lid), 2 the base's (accel-base, base), 1 not said. The first
 * accelerometer listed is the one Android turns the screen with.
 */
int placeRank(const std::string& dir) {
    std::string label, location;
    ::android::base::ReadFileToString(dir + "/label", &label);
    ::android::base::ReadFileToString(dir + "/location", &location);
    label = ::android::base::Trim(label);
    location = ::android::base::Trim(location);
    if (label == "accel-display" || location == "lid") return 0;
    if (label == "accel-base" || location == "base") return 2;
    return 1;
}

/** The IIO devices, the display's sensors first, then in the kernel's order. */
std::vector<std::string> listIioDevices() {
    struct Device {
        std::string dir;
        int rank;
        int number;
    };
    std::vector<Device> devices;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(kIioDevices, error)) {
        if (entry.path().filename().string().rfind("iio:device", 0) != 0) continue;
        std::string dir = entry.path().string();
        devices.push_back({dir, placeRank(dir), deviceNumber(dir)});
    }
    std::sort(devices.begin(), devices.end(), [](const Device& a, const Device& b) {
        return a.rank != b.rank ? a.rank < b.rank : a.number < b.number;
    });
    std::vector<std::string> dirs;
    for (const auto& device : devices) dirs.push_back(device.dir);
    return dirs;
}

}  // namespace

std::vector<std::shared_ptr<Sensor>> makeIioSensors(const std::function<int32_t()>& nextHandle,
                                                    ISensorsEventCallback* callback) {
    std::vector<std::shared_ptr<Sensor>> sensors;
    waitForIioDevices();
    for (const std::string& dir : listIioDevices()) {
        std::string name = readName(dir);
        for (const auto& [kind, factory] : kFactories) {
            auto sensor = factory(dir, name, nextHandle, callback);
            if (!sensor) continue;
            sensors.push_back(std::move(sensor));
            ALOGI("%s: %s (%s)", dir.c_str(), kind, name.c_str());
        }
    }
    if (sensors.empty()) ALOGI("no IIO sensors");
    return sensors;
}

}  // namespace aidl::android::hardware::sensors
