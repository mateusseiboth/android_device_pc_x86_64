// ADPF for a PC: a hint session is an app's (or SurfaceFlinger's or HWUI's) promise to finish its work
// in a target time. When a reported duration overruns the target, the CPU's response is raised for a
// moment (Controller::requestBoost), as it is for a touch. No per-thread placement or frequency: the
// CPU's own governor (intel_pstate, amd-pstate) does that.
#pragma once

#include "Controller.h"

#include <aidl/android/hardware/power/BnPowerHintSession.h>
#include <aidl/android/hardware/power/SessionConfig.h>
#include <aidl/android/hardware/power/SessionHint.h>
#include <aidl/android/hardware/power/SessionMode.h>
#include <aidl/android/hardware/power/WorkDuration.h>

#include <atomic>
#include <memory>
#include <vector>

namespace aidl::android::hardware::power::impl::pc {

// What `dumpsys android.hardware.power.IPower/default` shows of the sessions.
struct SessionStats {
    std::atomic<int64_t> created{0};
    std::atomic<int64_t> open{0};
    std::atomic<int64_t> reports{0};
    std::atomic<int64_t> overruns{0};
    std::atomic<int64_t> hints{0};
};

class HintSession : public BnPowerHintSession {
  public:
    HintSession(std::shared_ptr<::pc::power::Controller> controller,
                std::shared_ptr<SessionStats> stats, int64_t id, int64_t targetNanos);
    ~HintSession() override;

    ndk::ScopedAStatus updateTargetWorkDuration(int64_t targetDurationNanos) override;
    ndk::ScopedAStatus reportActualWorkDuration(
            const std::vector<WorkDuration>& durations) override;
    ndk::ScopedAStatus pause() override;
    ndk::ScopedAStatus resume() override;
    ndk::ScopedAStatus close() override;
    ndk::ScopedAStatus sendHint(SessionHint hint) override;
    ndk::ScopedAStatus setThreads(const std::vector<int32_t>& threadIds) override;
    ndk::ScopedAStatus setMode(SessionMode mode, bool enabled) override;
    ndk::ScopedAStatus getSessionConfig(SessionConfig* _aidl_return) override;

  private:
    std::shared_ptr<::pc::power::Controller> controller_;
    std::shared_ptr<SessionStats> stats_;
    const int64_t id_;
    std::atomic<int64_t> targetNanos_;
    std::atomic<bool> paused_{false};
    std::atomic<bool> closed_{false};
};

}  // namespace aidl::android::hardware::power::impl::pc
