#include "app/present_rate.h"

#include <algorithm>

namespace skynet::app {

void PresentRate::pump(Clock::time_point now, int presented) {
    // The first pump, or a count that went back: a new start.
    if (presented_ < 0 || presented < presented_) {
        last_ = now;
        presented_ = presented;
        return;
    }

    // No frame presented since the last pump: nothing to count yet.
    const int frames = presented - presented_;
    if (frames == 0) {
        return;
    }

    // The time since the last present, shared by the frames presented since
    // (a slow pump may see several).
    const float ms =
        std::chrono::duration<float, std::milli>(now - last_).count() /
        static_cast<float>(frames);
    const int added =
        std::min(frames, retroeng::devtools::FrameStats::capacity);
    for (int i = 0; i < added; ++i) {
        stats_.add(ms);
    }
    last_ = now;
    presented_ = presented;
}

}  // namespace skynet::app
