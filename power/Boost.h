// A short rise of the CPU's response, asked for by Android's boosts (touch, a window about to be
// drawn, an app launching) and by hint sessions whose work overran its target. The rise starts on
// the first request and ends at the latest time asked for: later requests only push the end back.
#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace pc::power {

class Booster {
  public:
    using Clock = std::chrono::steady_clock;

    // onStart and onEnd run on the Booster's own thread, never under its lock.
    Booster(std::function<void()> onStart, std::function<void()> onEnd);
    ~Booster();

    // Raises the response for at least this long from now.
    void request(std::chrono::milliseconds duration);

  private:
    void run();

    std::function<void()> onStart_;
    std::function<void()> onEnd_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Clock::time_point> until_;  // set while a boost is wanted
    bool active_ = false;                     // onStart ran and onEnd has not
    bool stop_ = false;
    std::thread thread_;  // last: it starts using the members above
};

}  // namespace pc::power
