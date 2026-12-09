#pragma once

// The debug overlay's samples read from a session alone: where the soldier is
// and the robots' counts. The game's F12 overlay (app/dev_overlay) adds what
// its window knows (the vehicle rig, the view distance); the editor's Inspect
// overlay shows them as they are.
//
//   GameSession --> GameSamples --> PlayerSample, RobotSample --> GameLines

#include <string>

#include "ui/devtools/game_lines.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::devtools {

class GameSamples {
public:
    /// The soldier: map, mission, phase, feet, look, health; `vehicle` as
    /// ride() has it, `view` empty.
    static PlayerSample player(campaign::GameSession& session);

    /// What he rides without a vehicle rig: on foot, a rocket, a torpedo.
    static std::string ride(campaign::GameSession& session);

    /// The robots alive, dead and waiting, and the path vehicles.
    static RobotSample robots(campaign::GameSession& session);
};

}  // namespace skynet::devtools
