#include "Boost.h"

#include <utility>

namespace pc::power {

Booster::Booster(std::function<void()> onStart, std::function<void()> onEnd)
    : onStart_(std::move(onStart)), onEnd_(std::move(onEnd)), thread_([this] { run(); }) {}

Booster::~Booster() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

void Booster::request(std::chrono::milliseconds duration) {
    const Clock::time_point until = Clock::now() + duration;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // A boost already running to a later time needs nothing: this is the common case, one
        // request per touch event.
        if (until_ && *until_ >= until) return;
        until_ = until;
    }
    wake_.notify_all();
}

void Booster::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stop_) {
        if (!until_) {
            wake_.wait(lock);
            continue;
        }
        if (!active_) {
            active_ = true;
            lock.unlock();
            onStart_();
            lock.lock();
            continue;
        }
        const Clock::time_point until = *until_;
        if (Clock::now() < until) {
            wake_.wait_until(lock, until);
            continue;
        }
        until_.reset();
        active_ = false;
        lock.unlock();
        onEnd_();
        lock.lock();
    }
}

}  // namespace pc::power
