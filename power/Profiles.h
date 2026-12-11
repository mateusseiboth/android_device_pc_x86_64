// Power profiles: the CPU's energy/performance preference (intel_pstate and amd-pstate EPP) and the
// firmware's ACPI platform profile, set together.
#pragma once

#include <string>
#include <vector>

namespace pc::power {

enum class Profile { kBalanced, kSaving, kPerformance };

// The name Settings stores in persist.sys.pc.power.profile.
const char* profileName(Profile profile);

// Unknown or empty names are the balanced profile.
Profile parseProfile(const std::string& name);

// The profiles at least one knob of this machine can apply, in Settings' order; empty when the
// machine has neither EPP nor a platform profile.
std::vector<Profile> availableProfiles();

// Every cpufreq policy directory (/sys/devices/system/cpu/cpufreq/policyN).
std::vector<std::string> listCpuPolicies();

// What the profile asks of amd-pstate's epp_boost ("1" or "0").
const char* profileEppBoost(Profile profile);

// Whether boosts and hint sessions raise the CPU's response in this profile.
bool profileBoosts(Profile profile);

// Only the CPUs' energy_performance_preference, as applyProfile writes it (the boosts take this
// route, so the firmware's platform profile and its fans stay as they are).
void applyEpp(Profile profile, bool onBattery);

// On a hybrid CPU the performance cores and the efficient cores get their own EPP, and the balanced
// profile asks for less on battery.
void applyProfile(Profile profile, bool onBattery);

}  // namespace pc::power
