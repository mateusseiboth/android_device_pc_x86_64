// IPower for a PC. LOW_POWER (Android's battery saver) switches to the saving profile; LAUNCH, the
// INTERACTION and DISPLAY_UPDATE_IMMINENT boosts and the ADPF hint sessions raise the CPU's response
// for a moment (never in the saving profile). Every other mode and boost is reported as unsupported,
// so the framework does not send them.
#pragma once

#include "Controller.h"
#include "HintSession.h"

#include <aidl/android/hardware/power/BnPower.h>
#include <aidl/android/hardware/power/SessionTag.h>

#include <atomic>
#include <memory>
#include <vector>

namespace aidl::android::hardware::power::impl::pc {

class Power : public BnPower {
  public:
    explicit Power(std::shared_ptr<::pc::power::Controller> controller);

    ndk::ScopedAStatus setMode(Mode type, bool enabled) override;
    ndk::ScopedAStatus isModeSupported(Mode type, bool* _aidl_return) override;
    ndk::ScopedAStatus setBoost(Boost type, int32_t durationMs) override;
    ndk::ScopedAStatus isBoostSupported(Boost type, bool* _aidl_return) override;
    ndk::ScopedAStatus createHintSession(int32_t tgid, int32_t uid,
                                         const std::vector<int32_t>& threadIds,
                                         int64_t durationNanos,
                                         std::shared_ptr<IPowerHintSession>* _aidl_return) override;
    ndk::ScopedAStatus getHintSessionPreferredRate(int64_t* _aidl_return) override;
    ndk::ScopedAStatus createHintSessionWithConfig(
            int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds,
            int64_t durationNanos, SessionTag tag, SessionConfig* config,
            std::shared_ptr<IPowerHintSession>* _aidl_return) override;
    ndk::ScopedAStatus getSessionChannel(int32_t tgid, int32_t uid,
                                         ChannelConfig* _aidl_return) override;
    ndk::ScopedAStatus closeSessionChannel(int32_t tgid, int32_t uid) override;
    ndk::ScopedAStatus getSupportInfo(SupportInfo* _aidl_return) override;
    ndk::ScopedAStatus getCpuHeadroom(const CpuHeadroomParams& params,
                                      CpuHeadroomResult* _aidl_return) override;
    ndk::ScopedAStatus getGpuHeadroom(const GpuHeadroomParams& params,
                                      GpuHeadroomResult* _aidl_return) override;
    ndk::ScopedAStatus sendCompositionData(const std::vector<CompositionData>& data) override;
    ndk::ScopedAStatus sendCompositionUpdate(const CompositionUpdate& update) override;

    // `dumpsys android.hardware.power.IPower/default`: what the HAL is doing, to prove that the
    // boosts and the sessions arrive.
    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    ndk::ScopedAStatus startSession(int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds,
                                    int64_t durationNanos, int64_t* id,
                                    std::shared_ptr<IPowerHintSession>* _aidl_return);

    std::shared_ptr<::pc::power::Controller> controller_;
    std::shared_ptr<SessionStats> stats_ = std::make_shared<SessionStats>();
    std::atomic<int64_t> nextSessionId_{1};
};

}  // namespace aidl::android::hardware::power::impl::pc
