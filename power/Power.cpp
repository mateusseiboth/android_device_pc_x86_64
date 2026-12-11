#include "Power.h"

#include <chrono>
#include <cstdio>
#include <map>
#include <utility>

namespace aidl::android::hardware::power::impl::pc {
namespace {

using std::chrono::milliseconds;

// The framework gives a duration to some boosts; these are for the ones that come without.
constexpr milliseconds kDefaultBoost{1000};
constexpr milliseconds kLaunchBoost{1000};
// The least time between two reports of a session (ADPF's preferred rate).
constexpr std::chrono::milliseconds kPreferredRate{2};

ndk::ScopedAStatus unsupported() {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

// What a mode does, and whether this PC can do it.
struct ModeHandler {
    void (*apply)(::pc::power::Controller&, bool enabled);
    bool (*isSupported)(::pc::power::Controller&);
};

const std::map<Mode, ModeHandler>& modeHandlers() {
    static const std::map<Mode, ModeHandler> handlers = {
            {Mode::LOW_POWER,
             {[](::pc::power::Controller& controller, bool enabled) { controller.setLowPower(enabled); },
              [](::pc::power::Controller& controller) { return controller.canSave(); }}},
            // The framework sends LAUNCH on and, when the app is up, off: the boost ends on its own.
            {Mode::LAUNCH,
             {[](::pc::power::Controller& controller, bool enabled) {
                  if (enabled) controller.requestBoost(kLaunchBoost);
              },
              [](::pc::power::Controller& controller) { return controller.canBoost(); }}},
    };
    return handlers;
}

// How long each boost lasts when the framework gives no duration.
const std::map<Boost, milliseconds>& boostDurations() {
    static const std::map<Boost, milliseconds> durations = {
            {Boost::INTERACTION, kDefaultBoost},
            {Boost::DISPLAY_UPDATE_IMMINENT, kDefaultBoost},
    };
    return durations;
}

// Bit n of a SupportInfo field is the support of the enum's value n.
template <typename E, typename Supported>
int64_t supportBits(const std::map<E, Supported>& table, bool supported) {
    int64_t bits = 0;
    for (const auto& entry : table) bits |= supported ? 1LL << static_cast<int32_t>(entry.first) : 0;
    return bits;
}

}  // namespace

Power::Power(std::shared_ptr<::pc::power::Controller> controller)
    : controller_(std::move(controller)) {}

ndk::ScopedAStatus Power::setMode(Mode type, bool enabled) {
    const auto handler = modeHandlers().find(type);
    if (handler != modeHandlers().end()) handler->second.apply(*controller_, enabled);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::isModeSupported(Mode type, bool* _aidl_return) {
    const auto handler = modeHandlers().find(type);
    *_aidl_return = handler != modeHandlers().end() && handler->second.isSupported(*controller_);
    return ndk::ScopedAStatus::ok();
}

// A PC CPU ramps up on its own (intel_pstate/amd-pstate with HWP/CPPC), but slowly for a touch:
// the boost asks for the performance EPP (and amd-pstate's epp_boost) for a moment.
ndk::ScopedAStatus Power::setBoost(Boost type, int32_t durationMs) {
    const auto duration = boostDurations().find(type);
    if (duration == boostDurations().end()) return ndk::ScopedAStatus::ok();
    controller_->requestBoost(durationMs > 0 ? milliseconds(durationMs) : duration->second);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::isBoostSupported(Boost type, bool* _aidl_return) {
    *_aidl_return = boostDurations().count(type) > 0 && controller_->canBoost();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::startSession(int32_t, int32_t, const std::vector<int32_t>& threadIds,
                                       int64_t durationNanos, int64_t* id,
                                       std::shared_ptr<IPowerHintSession>* _aidl_return) {
    *_aidl_return = nullptr;
    if (threadIds.empty()) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    if (!controller_->canBoost()) return unsupported();
    *id = nextSessionId_++;
    *_aidl_return = ndk::SharedRefBase::make<HintSession>(controller_, stats_, *id, durationNanos);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::createHintSession(int32_t tgid, int32_t uid,
                                            const std::vector<int32_t>& threadIds,
                                            int64_t durationNanos,
                                            std::shared_ptr<IPowerHintSession>* _aidl_return) {
    int64_t id = 0;
    return startSession(tgid, uid, threadIds, durationNanos, &id, _aidl_return);
}

// Sessions are polled, not queued: the framework asks for the preferred interval between reports.
ndk::ScopedAStatus Power::getHintSessionPreferredRate(int64_t* _aidl_return) {
    *_aidl_return = std::chrono::nanoseconds(kPreferredRate).count();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::createHintSessionWithConfig(
        int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos,
        SessionTag, SessionConfig* config, std::shared_ptr<IPowerHintSession>* _aidl_return) {
    return startSession(tgid, uid, threadIds, durationNanos, &config->id, _aidl_return);
}

ndk::ScopedAStatus Power::getSessionChannel(int32_t, int32_t, ChannelConfig*) {
    return unsupported();
}

ndk::ScopedAStatus Power::closeSessionChannel(int32_t, int32_t) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::getSupportInfo(SupportInfo* _aidl_return) {
    SupportInfo info;
    // Sessions are created with a config (createHintSessionWithConfig), which carries an id.
    info.usesSessions = true;
    for (const auto& handler : modeHandlers()) {
        if (handler.second.isSupported(*controller_)) info.modes |= 1LL << static_cast<int32_t>(handler.first);
    }
    info.boosts = supportBits(boostDurations(), controller_->canBoost());
    // The hints that raise the CPU's response (HintSession.cpp), and every session tag.
    info.sessionHints = (1LL << static_cast<int32_t>(SessionHint::CPU_LOAD_UP)) |
                        (1LL << static_cast<int32_t>(SessionHint::CPU_LOAD_SPIKE));
    info.sessionModes = 0;
    info.sessionTags = (1LL << (static_cast<int32_t>(SessionTag::SYSUI) + 1)) - 1;
    info.compositionData.isSupported = false;
    info.headroom.isCpuSupported = false;
    info.headroom.isGpuSupported = false;
    *_aidl_return = info;
    return ndk::ScopedAStatus::ok();
}

binder_status_t Power::dump(int fd, const char**, uint32_t) {
    const std::string text =
            controller_->describe() + "hint sessions created: " + std::to_string(stats_->created) +
            "\nhint sessions open: " + std::to_string(stats_->open) +
            "\nhint work durations reported: " + std::to_string(stats_->reports) +
            "\nhint overruns that boosted: " + std::to_string(stats_->overruns) +
            "\nhint hints received: " + std::to_string(stats_->hints) + "\n";
    dprintf(fd, "%s", text.c_str());
    return STATUS_OK;
}

ndk::ScopedAStatus Power::getCpuHeadroom(const CpuHeadroomParams&, CpuHeadroomResult*) {
    return unsupported();
}

ndk::ScopedAStatus Power::getGpuHeadroom(const GpuHeadroomParams&, GpuHeadroomResult*) {
    return unsupported();
}

ndk::ScopedAStatus Power::sendCompositionData(const std::vector<CompositionData>&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::sendCompositionUpdate(const CompositionUpdate&) {
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::power::impl::pc
