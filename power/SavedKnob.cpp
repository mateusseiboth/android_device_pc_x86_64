#include "SavedKnob.h"

#include "Sysfs.h"

#include <android-base/logging.h>
#include <android-base/properties.h>

namespace pc::power {

void SavedKnob::apply(bool saving) {
    set(saving ? std::optional<std::string>("0") : std::nullopt);
}

void SavedKnob::set(const std::optional<std::string>& value) {
    if ((applied_.has_value() && *applied_ == value) || !exists(path_)) return;
    if (!original_) findOriginal();
    const std::string target = value.value_or(*original_);
    // Nothing to undo when the value was never changed, by this run or by one that died.
    if (!value && !applied_.has_value() && !recorded_) {
        applied_.emplace(value);
        return;
    }
    // Recorded just before the first write of ours, so the record is never a value we wrote.
    if (value && !recorded_) recordOriginal();
    LOG(INFO) << name_ << " " << target;
    writeValue(path_, target);
    applied_.emplace(value);
}

// The record of an earlier run wins; without one, the value read now is the one to give back, as
// nothing of ours has been written yet.
void SavedKnob::findOriginal() {
    const std::string recorded = android::base::GetProperty(originalProp_, "");
    recorded_ = !recorded.empty();
    original_ = recorded_ ? recorded : readValue(path_);
}

void SavedKnob::recordOriginal() {
    android::base::SetProperty(originalProp_, *original_);
    recorded_ = true;
}

}  // namespace pc::power
