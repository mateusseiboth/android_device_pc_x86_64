#include "HintSession.h"

#include <android-base/logging.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <utility>

namespace aidl::android::hardware::power::impl::pc {
namespace {

using std::chrono::milliseconds;

// A short rise: the next report that overruns asks again.
constexpr milliseconds kOverrunBoost{200};
// A hint that says the work is about to grow gets a little longer.
constexpr milliseconds kLoadUpBoost{500};

// What each session hint asks of the CPU; the hints not listed ask for nothing.
const std::map<SessionHint, milliseconds>& hintBoosts() {
    static const std::map<SessionHint, milliseconds> boosts = {
            {SessionHint::CPU_LOAD_UP, kLoadUpBoost},
            {SessionHint::CPU_LOAD_SPIKE, kLoadUpBoost},
    };
    return boosts;
}

}  // namespace

HintSession::HintSession(std::shared_ptr<::pc::power::Controller> controller,
                         std::shared_ptr<SessionStats> stats, int64_t id, int64_t targetNanos)
    : controller_(std::move(controller)),
      stats_(std::move(stats)),
      id_(id),
      targetNanos_(targetNanos) {
    stats_->created++;
    stats_->open++;
}

HintSession::~HintSession() {
    // An app that died never calls close().
    close();
}

ndk::ScopedAStatus HintSession::updateTargetWorkDuration(int64_t targetDurationNanos) {
    targetNanos_ = targetDurationNanos;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::reportActualWorkDuration(
        const std::vector<WorkDuration>& durations) {
    stats_->reports += durations.size();
    const int64_t target = targetNanos_;
    // Without a positive target there is nothing to overrun.
    const bool overran = target > 0 && std::any_of(durations.begin(), durations.end(),
                                                   [target](const WorkDuration& duration) {
                                                       return duration.durationNanos > target;
                                                   });
    if (!overran || paused_ || closed_) return ndk::ScopedAStatus::ok();
    stats_->overruns++;
    controller_->requestBoost(kOverrunBoost);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::pause() {
    paused_ = true;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::resume() {
    paused_ = false;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::close() {
    if (!closed_.exchange(true)) stats_->open--;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::sendHint(SessionHint hint) {
    stats_->hints++;
    const auto boost = hintBoosts().find(hint);
    if (boost == hintBoosts().end() || paused_ || closed_) return ndk::ScopedAStatus::ok();
    controller_->requestBoost(boost->second);
    return ndk::ScopedAStatus::ok();
}

// The threads are the app's own; nothing here places them.
ndk::ScopedAStatus HintSession::setThreads(const std::vector<int32_t>& threadIds) {
    if (threadIds.empty()) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::setMode(SessionMode, bool) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::getSessionConfig(SessionConfig* _aidl_return) {
    _aidl_return->id = id_;
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::power::impl::pc
