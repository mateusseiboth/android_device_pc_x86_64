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

#include "battery_pack.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <regex>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace pc::health {
namespace {

std::string readText(const std::string& path) {
    std::ifstream input(path);
    std::string text{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()
    };

    const auto first = text.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) return "";

    const auto last = text.find_last_not_of(" \t\r\n\f\v");
    return text.substr(first, last - first + 1);
}

bool parseInteger(const std::string& text, int64_t* value) {
    if (text.empty()) return false;
    const auto result = std::from_chars(
            text.data(), text.data() + text.size(), *value);
    return result.ec == std::errc{} &&
            result.ptr == text.data() + text.size();
}

std::optional<int64_t> readNumber(const std::string& path) {
    int64_t value = 0;
    if (!parseInteger(readText(path), &value) || value <= 0)
        return std::nullopt;
    return value;
}

}  // namespace

bool isPcBattery(const std::string& dir) {
    return readText(dir + "/type") == "Battery" &&
            readText(dir + "/scope") != "Device" &&
            readText(dir + "/present") != "0" &&
            readText(dir + "/type") == "Battery";
}

// Enumerate present internal batteries in a deterministic order.
std::optional<std::vector<std::string>> listBatteries(
        const std::string& base) {
    std::error_code error;
    std::vector<std::string> batteries;
    std::filesystem::directory_iterator it(base, error), end;
    for (; !error && it != end; it.increment(error)) {
        const std::string dir = it->path();
        if (!isPcBattery(dir)) continue;
        batteries.push_back(dir);
    }
    if (error) return std::nullopt;
    std::sort(batteries.begin(), batteries.end());
    return batteries;
}


// Individual battery readings in native Linux power_supply units.
// Missing values remain distinct from valid zero readings.


std::optional<int64_t> readMeasurement(
        const std::string& path, bool allowNegative = false) {
    int64_t value = 0;
    if (!parseInteger(readText(path), &value))
        return std::nullopt;
    if (!allowNegative && value < 0)
        return std::nullopt;
    return value;
}

BatteryPack readBatteryPack(const std::string& dir) {
    BatteryPack pack;
    pack.name = std::filesystem::path(dir).filename().string();
    pack.status = readText(dir + "/status");

    pack.capacity = readMeasurement(dir + "/capacity");
    if (pack.capacity)
        pack.capacity = std::clamp<int64_t>(*pack.capacity, 0, 100);

    pack.energyNow = readMeasurement(dir + "/energy_now");
    pack.energyFull = readNumber(dir + "/energy_full");
    pack.energyDesign = readNumber(dir + "/energy_full_design");

    pack.chargeNow = readMeasurement(dir + "/charge_now");
    pack.chargeFull = readNumber(dir + "/charge_full");
    pack.chargeDesign = readNumber(dir + "/charge_full_design");

    pack.voltage = readNumber(dir + "/voltage_now");
    pack.designVoltage = readNumber(dir + "/voltage_min_design");

    pack.power = readMeasurement(dir + "/power_now");
    pack.current = readMeasurement(dir + "/current_now", true);
    pack.cycleCount = readNumber(dir + "/cycle_count");

    return pack;
}

std::optional<std::vector<BatteryPack>> readBatteryPacks(
        const std::string& base) {
    auto batteries = listBatteries(base);
    if (!batteries) return std::nullopt;

    std::vector<BatteryPack> packs;
    packs.reserve(batteries->size());

    for (const auto& dir : *batteries)
        packs.push_back(readBatteryPack(dir));

    return packs;
}

std::optional<int32_t> combinedCycleCount(const std::vector<BatteryPack>& packs) {
    std::optional<int64_t> most;
    for (const auto& pack : packs) {
        if (pack.cycleCount && (!most || *pack.cycleCount > *most)) most = pack.cycleCount;
    }
    if (!most || *most > INT32_MAX) return std::nullopt;
    return static_cast<int32_t>(*most);
}

std::optional<int32_t> stateOfHealthPercent(const std::vector<BatteryPack>& packs) {
    if (packs.empty()) return std::nullopt;
    const bool energy = std::all_of(packs.begin(), packs.end(), [](const BatteryPack& pack) {
        return pack.energyFull && pack.energyDesign;
    });
    const bool charge = std::all_of(packs.begin(), packs.end(), [](const BatteryPack& pack) {
        return pack.chargeFull && pack.chargeDesign;
    });
    if (!energy && !charge) return std::nullopt;
    double full = 0;
    double design = 0;
    for (const auto& pack : packs) {
        full += static_cast<double>(energy ? *pack.energyFull : *pack.chargeFull);
        design += static_cast<double>(energy ? *pack.energyDesign : *pack.chargeDesign);
    }
    return static_cast<int32_t>(std::lround(std::min(100.0, 100.0 * full / design)));
}

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool namesBattery(const std::string& name) {
    static const std::regex pattern("battery([_-]?therm(al)?)?|t?batt?[0-9]?|bat[_-]?therm");
    return std::regex_match(lower(name), pattern);
}

// Millidegrees in, tenths out; empty when the reading cannot be a battery's.
std::optional<int32_t> plausibleTenths(const std::string& path) {
    const auto milli = readMeasurement(path, true);
    if (!milli || *milli < -20000 || *milli > 80000) return std::nullopt;
    return static_cast<int32_t>(*milli / 100);
}

std::vector<std::string> listDir(const std::string& base) {
    std::error_code error;
    std::vector<std::string> entries;
    std::filesystem::directory_iterator it(base, error), end;
    for (; !error && it != end; it.increment(error)) entries.push_back(it->path());
    std::sort(entries.begin(), entries.end());
    return entries;
}

std::optional<int32_t> fromThermalZones(const std::string& thermal) {
    for (const auto& zone : listDir(thermal)) {
        if (!namesBattery(readText(zone + "/type"))) continue;
        if (auto tenths = plausibleTenths(zone + "/temp")) return tenths;
    }
    return std::nullopt;
}

std::optional<int32_t> fromHwmon(const std::string& hwmon) {
    for (const auto& device : listDir(hwmon)) {
        for (int input = 1; input <= 16; ++input) {
            const std::string prefix = device + "/temp" + std::to_string(input);
            if (!namesBattery(readText(prefix + "_label"))) continue;
            if (auto tenths = plausibleTenths(prefix + "_input")) return tenths;
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<int32_t> findBatteryTemperature(const std::string& thermal, const std::string& hwmon) {
    if (auto tenths = fromThermalZones(thermal)) return tenths;
    return fromHwmon(hwmon);
}

}  // namespace pc::health
