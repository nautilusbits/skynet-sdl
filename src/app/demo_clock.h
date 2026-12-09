#pragma once

// The playback's clock, shared by the campaign's demos and the network's.

#include <string>

namespace skynet::app {

struct DemoClock {
    /// The demo playing.
    std::string name;
    bool paused = false;
    double speed = 1.0;
    /// A network demo played to its end (its clock stops; the HUD says so).
    bool over = false;
    /// A timedemo: one step a frame, unpaced, the rate reported.
    bool timed = false;
    /// --timedemo: the program ends with the demo.
    bool quits = false;
};

}  // namespace skynet::app
