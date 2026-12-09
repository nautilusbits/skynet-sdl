#pragma once

// The FPS readout's frames: the frames presented, not the simulation's pumps.
// In split mode the simulation pumps on its own thread and main presents;
// each pump reads main's presented count and adds the frames presented since
// as frames of the readout, sharing the time since the last present.
//
//   pump at 0.0 ms, presented 10   -> nothing new
//   pump at 0.5 ms, presented 10   -> nothing new
//   pump at 16.7 ms, presented 11  -> one frame of 16.7 ms

#include <chrono>

#include "retroeng/core/frame_stats.h"

namespace skynet::app {

class PresentRate {
public:
    using Clock = std::chrono::steady_clock;

    /// A pump at `now` saw `presented` frames presented so far.
    void pump(Clock::time_point now, int presented);

    /// The presented frames of about the last second.
    retroeng::devtools::FrameSummary summary() const {
        return stats_.summary();
    }

private:
    retroeng::devtools::FrameStats stats_;
    Clock::time_point last_{};
    int presented_ = -1;
};

}  // namespace skynet::app
