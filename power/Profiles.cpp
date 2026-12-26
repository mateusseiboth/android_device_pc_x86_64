#include "Profiles.h"

#include "CoreTypes.h"
#include "Sysfs.h"

#include <android-base/logging.h>
#include <android-base/strings.h>

#include <array>

namespace pc::power {
namespace {

constexpr char kCpuPolicies[] = "/sys/devices/system/cpu/cpufreq";
constexpr char kPlatformProfile[] = "/sys/firmware/acpi/platform_profile";
constexpr char kPlatformProfileChoices[] = "/sys/firmware/acpi/platform_profile_choices";

// What a hybrid CPU's performance and efficient cores each ask for, best match first.
struct CoreEpp {
    std::vector<std::string> performance;
    std::vector<std::string> efficient;
};

// What each profile asks of each knob, best match first: machines name the same idea differently
// (ThinkPads say low-power, ASUS says quiet, Dell and HP say cool). epp is the value for every
// policy that is not one kind of core (and the fallback of the other two); the hybrid CPU's cores
// get their own, which follows the power source.
struct ProfileValues {
    Profile profile;
    const char* name;
    std::vector<std::string> epp;
    CoreEpp eppBattery;
    CoreEpp eppAc;
    std::vector<std::string> platform;
    // amd-pstate's epp_boost: only the balanced profile asks for it (the others are at the ends
    // of the scale already, or save power).
    const char* eppBoost;
    // Whether Android's boosts and hint sessions raise the CPU's response in this profile.
    bool boosts;
};

const std::array<ProfileValues, 3>& profileTable() {
    static const std::array<ProfileValues, 3> table = {{
            {Profile::kBalanced,
             "balanced",
             {"balance_performance", "default"},
             {{"balance_power"}, {"power"}},
             {{"balance_performance"}, {"balance_power"}},
             {"balanced"},
             "1",
             true},
            {Profile::kSaving,
             "saving",
             {"power", "balance_power"},
             {{"power"}, {"power"}},
             {{"power"}, {"power"}},
             {"low-power", "quiet", "cool"},
             "0",
             false},
            {Profile::kPerformance,
             "performance",
             {"performance"},
             {{"performance"}, {"balance_performance"}},
             {{"performance"}, {"balance_performance"}},
             {"performance", "balanced-performance"},
             "0",
             true},
    }};
    return table;
}

const ProfileValues& valuesOf(Profile profile) {
    for (const ProfileValues& values : profileTable()) {
        if (values.profile == profile) return values;
    }
    return profileTable()[0];
}

// A CPU with one kind of core (and a policy over both kinds) takes the performance cores' value, so
// the balanced profile follows the power source there too: on battery a Surface Pro 6's i5-8250U kept
// balance_performance, where a hybrid CPU's performance cores take balance_power (#466).
std::vector<std::string> eppWanted(const ProfileValues& values, CoreClass core, bool onBattery) {
    const CoreEpp& epp = onBattery ? values.eppBattery : values.eppAc;
    std::vector<std::string> wanted = core == CoreClass::kEfficient ? epp.efficient : epp.performance;
    wanted.insert(wanted.end(), values.epp.begin(), values.epp.end());
    return wanted;
}

std::string eppChoice(const std::string& policy, const ProfileValues& values, bool onBattery) {
    return firstOffered(eppWanted(values, classifyPolicy(policy), onBattery),
                        readChoices(policy + "/energy_performance_available_preferences"));
}

std::string platformChoice(const ProfileValues& values) {
    return firstOffered(values.platform, readChoices(kPlatformProfileChoices));
}

bool canApply(const ProfileValues& values) {
    if (!platformChoice(values).empty()) return true;
    for (const std::string& policy : listCpuPolicies()) {
        if (!eppChoice(policy, values, false).empty()) return true;
    }
    return false;
}

}  // namespace

std::vector<std::string> listCpuPolicies() {
    std::vector<std::string> policies;
    for (const std::string& name : listDir(kCpuPolicies)) {
        if (android::base::StartsWith(name, "policy")) {
            policies.push_back(std::string(kCpuPolicies) + "/" + name);
        }
    }
    return policies;
}

const char* profileName(Profile profile) {
    return valuesOf(profile).name;
}

Profile parseProfile(const std::string& name) {
    for (const ProfileValues& values : profileTable()) {
        if (name == values.name) return values.profile;
    }
    return Profile::kBalanced;
}

std::vector<Profile> availableProfiles() {
    std::vector<Profile> profiles;
    for (const ProfileValues& values : profileTable()) {
        if (canApply(values)) profiles.push_back(values.profile);
    }
    return profiles;
}

const char* profileEppBoost(Profile profile) {
    return valuesOf(profile).eppBoost;
}

bool profileBoosts(Profile profile) {
    return valuesOf(profile).boosts;
}

void applyEpp(Profile profile, bool onBattery) {
    const ProfileValues& values = valuesOf(profile);
    // intel_pstate refuses an EPP other than performance while the CPU runs the performance
    // governor; that refusal is logged and the platform profile still applies.
    for (const std::string& policy : listCpuPolicies()) {
        const std::string epp = eppChoice(policy, values, onBattery);
        if (!epp.empty()) writeValue(policy + "/energy_performance_preference", epp);
    }
}

void applyProfile(Profile profile, bool onBattery) {
    const ProfileValues& values = valuesOf(profile);
    LOG(INFO) << "profile " << values.name << (onBattery ? " on battery" : " on AC");
    applyEpp(profile, onBattery);
    const std::string platform = platformChoice(values);
    if (!platform.empty()) writeValue(kPlatformProfile, platform);
}

}  // namespace pc::power
