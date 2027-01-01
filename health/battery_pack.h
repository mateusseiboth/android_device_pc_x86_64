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

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pc::health {

struct BatteryPack {
    std::string name;
    std::string status;
    std::optional<int64_t> capacity;
    std::optional<int64_t> energyNow;
    std::optional<int64_t> energyFull;
    std::optional<int64_t> energyDesign;
    std::optional<int64_t> chargeNow;
    std::optional<int64_t> chargeFull;
    std::optional<int64_t> chargeDesign;
    std::optional<int64_t> voltage;
    std::optional<int64_t> designVoltage;
    std::optional<int64_t> power;
    std::optional<int64_t> current;
    std::optional<int64_t> cycleCount;
};

// A power_supply folder that is the PC's own battery: type Battery, not a device's (a mouse's, a pen's or a game
// controller's, scope Device) and present. The type is read again last: a controller that disconnects while it is
// read (a DualSense over Bluetooth, #665) loses its files between two reads, an empty scope then looked like a
// battery of the PC's, and its level read 0 from the folder that was gone.
bool isPcBattery(const std::string& dir);

std::optional<std::vector<std::string>> listBatteries(
        const std::string& base = "/sys/class/power_supply");

std::optional<std::vector<BatteryPack>> readBatteryPacks(
        const std::string& base = "/sys/class/power_supply");

// The most charge cycles any pack counted; empty when none reports a count (ACPI's -1 is unknown).
std::optional<int32_t> combinedCycleCount(const std::vector<BatteryPack>& packs);

// What the packs hold when full, in percent of what they held new (energy where every pack reports it,
// else charge), at most 100; empty without a design capacity.
std::optional<int32_t> stateOfHealthPercent(const std::vector<BatteryPack>& packs);

// The battery's temperature in tenths of a degree Celsius from a sensor named for it, for batteries whose
// power_supply has no temp file: a thermal zone whose type names the battery (battery, BAT0, TBAT,
// bat_therm...) or an hwmon input labeled Battery (cros_ec). Only names that say battery, as Android shuts
// the PC down when the battery reads 68 degrees; readings outside -20 to 80 degrees are left out.
std::optional<int32_t> findBatteryTemperature(
        const std::string& thermal = "/sys/class/thermal",
        const std::string& hwmon = "/sys/class/hwmon");

}  // namespace pc::health
