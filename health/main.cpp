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

// The health HAL of a PC: AOSP's default one (libhealth_aidl_impl) with two changes for ACPI batteries.
//
// A reading every minute while awake. HealthLoop's own awake poll is the epoll timeout, which every binder
// call and uevent starts over, and many laptops' firmware sends no uevent when the charge changes: the level
// could stay up to the 10 minutes of the suspend alarm behind. Our timer is CLOCK_MONOTONIC, so it neither
// counts nor wakes the PC from suspend.
//
// Charge and current from energy and power. Many ACPI batteries report energy_* (uWh) and power_now (uW)
// instead of charge_* and current_*: Android then sees a battery of a few mAh and no current. They are worked
// out with the battery's voltage (voltage_now, else voltage_min_design).

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <android/binder_interface_utils.h>
#include <health-impl/Health.h>
#include <health/utils.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <cmath>
#include <limits>
#include <vector>
#include <filesystem>
#include <optional>
#include <string>

using aidl::android::hardware::health::BatteryStatus;
using aidl::android::hardware::health::HalHealthLoop;
using aidl::android::hardware::health::Health;
using aidl::android::hardware::health::HealthInfo;

namespace {

constexpr char kInstanceName[] = "default";
constexpr char kPowerSupplies[] = "/sys/class/power_supply";
constexpr time_t kAwakeReadSeconds = 60;
constexpr int kSleepBatteryCheckSeconds = 60 * 60;

std::string readText(const std::string& path) {
    std::string text;
    ::android::base::ReadFileToString(path, &text);
    return ::android::base::Trim(text);
}

std::optional<int64_t> readNumber(const std::string& path) {
    int64_t value = 0;
    if (!::android::base::ParseInt(readText(path), &value) || value <= 0) return std::nullopt;
    return value;
}

// The PC's own battery: type Battery, and not a device's (a mouse's or a pen's, scope Device).
std::optional<std::string> findBattery() {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(kPowerSupplies, error)) {
        std::string dir = entry.path();
        if (readText(dir + "/type") != "Battery" || readText(dir + "/scope") == "Device") continue;
        if (readText(dir + "/present") == "0") continue;
        return dir;
    }
    return std::nullopt;
}

// uWh over uV is uAh (and uW over uV is uA), kept within an int.
int toMicro(int64_t microWattish, int64_t microVolts) {
    int64_t value = microWattish * 1000000 / microVolts;
    return value > INT32_MAX ? INT32_MAX : static_cast<int>(value);
}


// Sum energy, not percentages or charge at differing pack voltages.
struct EnergyTotals {
    int64_t now = 0;
    int64_t full = 0;
    int64_t design = 0;
    int64_t referenceVolts = 0;
    int64_t netPower = 0;
    std::vector<std::string> packs;
    bool powerKnown = true;
    bool charging = false;
    bool discharging = false;
    bool allFull = true;
    bool statusKnown = true;

    BatteryStatus status() const {
        if (!statusKnown) return BatteryStatus::UNKNOWN;
        if (charging && discharging) {
            if (!powerKnown || netPower == 0) return BatteryStatus::UNKNOWN;
            return netPower > 0 ? BatteryStatus::CHARGING : BatteryStatus::DISCHARGING;
        }
        if (charging) return BatteryStatus::CHARGING;
        if (discharging) return BatteryStatus::DISCHARGING;
        return allFull ? BatteryStatus::FULL : BatteryStatus::NOT_CHARGING;
    }

    int32_t level() const {
        return static_cast<int32_t>(std::lround(100.0 *
                std::min(now, full) / full));
    }
};

// Time-weighted exponential smoothing, reset on topology or direction changes.
class CurrentAverage {
    std::vector<std::string> packs_;
    int64_t last_ = -1;
    double average_ = 0;
    int direction_ = 0;
public:
    void reset() { last_ = -1; }
    int32_t sample(int32_t current, int64_t seconds,
                   const std::vector<std::string>& packs) {
        const int direction = (current > 0) - (current < 0);
        if (last_ < 0 || seconds < last_ || seconds - last_ > 180 ||
            packs != packs_ || direction != direction_) {
            average_ = current;
        } else {
            const double weight = -std::expm1(-(seconds - last_) / 60.0);
            average_ += weight * (current - average_);
        }
        last_ = seconds;
        packs_ = packs;
        direction_ = direction;
        return static_cast<int32_t>(std::lround(average_));
    }
};

std::optional<EnergyTotals> aggregateEnergy(const std::string& base = kPowerSupplies) {
    std::error_code error;
    std::vector<std::string> batteries;
    std::filesystem::directory_iterator it(base, error), end;
    for (; !error && it != end; it.increment(error)) {
        const std::string dir = it->path();
        if (readText(dir + "/type") != "Battery" ||
            readText(dir + "/scope") == "Device" ||
            readText(dir + "/present") == "0") continue;
        batteries.push_back(dir);
    }
    if (error || batteries.empty()) return std::nullopt;
    std::sort(batteries.begin(), batteries.end());
    EnergyTotals total;
    total.packs = batteries;
    // Bound the totals to keep conversions to nWh and uAh in range.
    constexpr int64_t limit = std::numeric_limits<int64_t>::max() / 1000000;
    for (const auto& dir : batteries) {
        int64_t now;
        auto full = readNumber(dir + "/energy_full");
        if (!::android::base::ParseInt(readText(dir + "/energy_now"), &now) ||
            now < 0 || !full) return std::nullopt;
        auto design = readNumber(dir + "/energy_full_design").value_or(*full);
        if (now > limit - total.now || *full > limit - total.full ||
            design > limit - total.design) return std::nullopt;
        if (!total.referenceVolts) {
            auto voltage = readNumber(dir + "/voltage_min_design");
            if (!voltage) voltage = readNumber(dir + "/voltage_now");
            if (!voltage) return std::nullopt;
            total.referenceVolts = *voltage;
        }
        const auto status = readText(dir + "/status");
        total.charging |= status == "Charging";
        total.discharging |= status == "Discharging";
        total.allFull &= status == "Full";
        total.statusKnown &= status == "Charging" || status == "Discharging" ||
                status == "Full" || status == "Not charging";
        int64_t power = 0;
        if (!::android::base::ParseInt(readText(dir + "/power_now"), &power) ||
            power < 0 || power > limit ||
            (status != "Charging" && status != "Discharging" && power != 0)) {
            total.powerKnown = false;
        } else {
            const int64_t signedPower = status == "Discharging" ? -power : power;
            if (signedPower > limit - total.netPower ||
                signedPower < -limit - total.netPower) total.powerKnown = false;
            else total.netPower += signedPower;
        }
        total.now += now;
        total.full += *full;
        total.design += design;
    }
    return total;
}

void fillFromEnergy(HealthInfo* info) {
    std::optional<std::string> battery = findBattery();
    if (!battery) return;
    std::optional<int64_t> energyNow = readNumber(*battery + "/energy_now");
    std::optional<int64_t> volts = readNumber(*battery + "/voltage_now");
    if (!volts) volts = readNumber(*battery + "/voltage_min_design");
    if (!energyNow || !volts) return;

    if (info->batteryChargeCounterUah <= 0) info->batteryChargeCounterUah = toMicro(*energyNow, *volts);
    std::optional<int64_t> energyFull = readNumber(*battery + "/energy_full");
    std::optional<int64_t> energyDesign = readNumber(*battery + "/energy_full_design");
    if (info->batteryFullChargeUah <= 0 && energyFull) info->batteryFullChargeUah = toMicro(*energyFull, *volts);
    if (info->batteryFullChargeDesignCapacityUah <= 0 && (energyDesign || energyFull))
        info->batteryFullChargeDesignCapacityUah = toMicro((energyDesign ? *energyDesign : *energyFull), *volts);

    // Android's current is negative while the battery discharges.
    std::optional<int64_t> power = readNumber(*battery + "/power_now");
    if (!power || info->batteryCurrentMicroamps != 0) return;
    int current = toMicro(*power, *volts);
    if (info->batteryStatus == BatteryStatus::DISCHARGING) current = -current;
    info->batteryCurrentMicroamps = current;
    if (info->batteryCurrentAverageMicroamps == 0) info->batteryCurrentAverageMicroamps = current;
}

class PcHealth : public Health {
    std::mutex averageMutex_;
    CurrentAverage average_;
  public:
    using Health::Health;

    ndk::ScopedAStatus getCurrentNowMicroamps(int32_t* out) override {
        auto total = aggregateEnergy();
        if (!total || total->packs.size() < 2 || !total->powerKnown) return Health::getCurrentNowMicroamps(out);
        HealthInfo info;
        auto result = getHealthInfo(&info);
        if (!result.isOk()) return result;
        *out = info.batteryCurrentMicroamps;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getCurrentAverageMicroamps(int32_t* out) override {
        auto total = aggregateEnergy();
        if (!total || total->packs.size() < 2 || !total->powerKnown) return Health::getCurrentAverageMicroamps(out);
        HealthInfo info;
        auto result = getHealthInfo(&info);
        if (!result.isOk()) return result;
        *out = info.batteryCurrentAverageMicroamps;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getCapacity(int32_t* out) override {
        if (auto total = aggregateEnergy(); total && total->packs.size() > 1) {
            *out = total->level();
            return ndk::ScopedAStatus::ok();
        }
        return Health::getCapacity(out);
    }

    ndk::ScopedAStatus getChargeCounterUah(int32_t* out) override {
        if (auto total = aggregateEnergy(); total && total->packs.size() > 1) {
            *out = toMicro(total->now, total->referenceVolts);
            return ndk::ScopedAStatus::ok();
        }
        return Health::getChargeCounterUah(out);
    }

    ndk::ScopedAStatus getEnergyCounterNwh(int64_t* out) override {
        if (auto total = aggregateEnergy(); total && total->packs.size() > 1) {
            *out = total->now * 1000;
            return ndk::ScopedAStatus::ok();
        }
        return Health::getEnergyCounterNwh(out);
    }

    void OnInit(HalHealthLoop* loop, struct healthd_config* config) override {
        Health::OnInit(loop, config);
        int fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
        if (fd < 0) {
            PLOG(ERROR) << "timerfd_create";
            return;
        }
        struct itimerspec period = {{kAwakeReadSeconds, 0}, {kAwakeReadSeconds, 0}};
        timerfd_settime(fd, 0, &period, nullptr);
        std::shared_ptr<PcHealth> thiz = ref<PcHealth>();
        auto onTimer = [thiz, fd](auto*, uint32_t) {
            uint64_t expirations = 0;
            if (read(fd, &expirations, sizeof expirations) < 0) return;
            thiz->update();
        };
        if (loop->RegisterEvent(fd, onTimer, EVENT_NO_WAKEUP_FD) != 0)
            PLOG(ERROR) << "cannot register the reading timer";
    }

  protected:
    // An old battery's firmware can report more charge left than its full capacity, and the kernel's
    // capacity then passes 100 (296% on a Dell N5110, #1): the level stays between 0 and 100.
    void UpdateHealthInfo(HealthInfo* info) override {
        info->batteryLevel = std::clamp(info->batteryLevel, 0, 100);
        fillFromEnergy(info);
        std::lock_guard<std::mutex> lock(averageMutex_);
        if (auto total = aggregateEnergy(); total && total->packs.size() > 1) {
            info->batteryPresent = true;
            info->batteryLevel = total->level();
            info->batteryChargeCounterUah = toMicro(total->now, total->referenceVolts);
            info->batteryFullChargeUah = toMicro(total->full, total->referenceVolts);
            info->batteryFullChargeDesignCapacityUah = toMicro(total->design, total->referenceVolts);
            if (total->powerKnown) {
                const int current = toMicro(std::abs(total->netPower), total->referenceVolts);
                info->batteryCurrentMicroamps = total->netPower < 0 ? -current : current;
                struct timespec now {};
                if (clock_gettime(CLOCK_BOOTTIME, &now) == 0) {
                    info->batteryCurrentAverageMicroamps = average_.sample(
                            info->batteryCurrentMicroamps, now.tv_sec, total->packs);
                } else average_.reset();
            } else average_.reset();
            info->batteryStatus = total->status();
        } else average_.reset();
    }
};

}  // namespace

int main() {
    auto config = std::make_unique<healthd_config>();
    ::android::hardware::health::InitHealthdConfig(config.get());
    // HealthLoop's wake alarm (CLOCK_BOOTTIME_ALARM) fires every periodic_chores_interval_fast,
    // 60 s, while a charger is online, so a PC on AC never slept longer than that (#323). On AC
    // there is no battery to watch during sleep, and readings while awake come from our own
    // monotonic timer in OnInit. -1 disarms the alarm on AC.
    config->periodic_chores_interval_fast = -1;
    // On battery the alarm fired every periodic_chores_interval_slow, 10 minutes, and every
    // resume from S3 spins a hard disk up again: a Latitude E6430 with the lid closed did it
    // every few minutes (#593). An hour still catches a battery that runs low during sleep, and
    // each doze maintenance window (1, 2, 4, 6 hours apart) reads it too.
    config->periodic_chores_interval_slow = kSleepBatteryCheckSeconds;
    auto binder = ndk::SharedRefBase::make<PcHealth>(kInstanceName, std::move(config));
    LOG(INFO) << "Starting health HAL.";
    auto loop = std::make_shared<HalHealthLoop>(binder, binder);
    return loop->StartLoop();
}
