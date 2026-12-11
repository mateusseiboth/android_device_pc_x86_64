// A sysfs switch the HAL turns off to save power and gives back as it found it. The value found is
// also kept in a property, which outlives the HAL until reboot (as the kernel's state does): a HAL
// that died while saving finds the real original there instead of reading the 0 it wrote.
#pragma once

#include <optional>
#include <string>
#include <utility>

namespace pc::power {

class SavedKnob {
  public:
    SavedKnob(std::string name, std::string path, std::string originalProp)
        : name_(std::move(name)), path_(std::move(path)), originalProp_(std::move(originalProp)) {}

    // saving: writes 0. Otherwise writes the value found the first time, so a switch that was off
    // stays off. A first call that finds a record of a previous run puts that value back even without
    // saving, since the previous HAL may have died with the knob off. Does nothing when the file is missing, and when the state did not change.
    void apply(bool saving);

    // Writes the value, or gives the original back when there is none. Same rules as apply, which is
    // set("0") while saving and set(nullopt) otherwise.
    void set(const std::optional<std::string>& value);

  private:
    void findOriginal();
    void recordOriginal();

    std::string name_;
    std::string path_;
    std::string originalProp_;
    std::optional<std::string> original_;
    bool recorded_ = false;  // the property holds the original
    std::optional<std::optional<std::string>> applied_;  // what was last asked for
};

}  // namespace pc::power
