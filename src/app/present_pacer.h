#pragma once

// The split loop's simulation waits for main's presents: before a pump it
// waits until main has taken the frame it submitted last. Without it the
// simulation and the frame build run flat out while the screen shows 60 of
// them (Latency::Low drops the rest): a busy loop, uneven pacing.
//
//   simulation: wait -> pump, ticks -> submit F1 -> wait ........ -> pump ...
//   main:                                  take F1 -> present ->|

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace skynet::app {

class PresentPacer {
public:
    /// Simulation: a frame went to the frame build.
    void submitted();
    /// Main: a built frame was taken to the screen.
    void taken();
    /// Simulation: waits (at most `limit`) until the frame submitted last is
    /// taken.
    void wait(std::chrono::milliseconds limit);

private:
    std::mutex mutex_;
    std::condition_variable taken_cv_;
    bool owed_ = false;
};

}  // namespace skynet::app
