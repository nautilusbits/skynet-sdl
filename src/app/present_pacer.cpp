#include "app/present_pacer.h"

namespace skynet::app {

void PresentPacer::submitted() {
    const std::lock_guard<std::mutex> lock(mutex_);
    owed_ = true;
}

void PresentPacer::taken() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        owed_ = false;
    }
    taken_cv_.notify_one();
}

void PresentPacer::wait(std::chrono::milliseconds limit) {
    // The limit: a frame main never takes (stopped building) holds nothing.
    std::unique_lock<std::mutex> lock(mutex_);
    taken_cv_.wait_for(lock, limit, [this] { return !owed_; });
    owed_ = false;
}

}  // namespace skynet::app
