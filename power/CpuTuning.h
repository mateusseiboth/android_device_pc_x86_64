// The CPU's turbo and its idle states (C-states), as Settings chooses them.
#pragma once

#include <string>

namespace pc::power {

// Whether this PC can switch turbo: intel_pstate's no_turbo or cpufreq's boost (acpi-cpufreq,
// amd-pstate).
bool hasTurboControl();
void applyTurbo(bool enabled);

// amd-pstate's per-core EPP boost (kernel/patches/0102): a core that stays busy gets EPP performance.
// Only a module parameter, so the HAL writes it; it works in active mode only.
constexpr char kEppBoost[] = "/sys/module/amd_pstate/parameters/epp_boost";
bool hasEppBoost();

// How deep the CPU may sleep when idle: every state, the light ones, or only the shallow ones
// (lower latency, more power). Stored in persist.sys.pc.power.cstates.
enum class CStates { kAll, kLight, kShallow };

const char* cstatesName(CStates states);
// Unknown or empty names allow every state.
CStates parseCStates(const std::string& name);
// Whether the CPUs have idle states to limit.
bool hasCStates();
void applyCStates(CStates states);

}  // namespace pc::power
