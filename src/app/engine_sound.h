#pragma once

// The vehicle's engine loop while riding (careng1 for the jeep, hk2 for the
// HK).

#include <memory>

#include "audio/sound_bank.h"

namespace skynet::campaign {
class GameSession;
}
namespace skynet::vehicles {
class VehicleRig;
}

namespace skynet::app {

class EngineSound {
public:
    /// One tick: the loop the ride wants, at the soldier's eye. Null `sounds`:
    /// no sound.
    void tick(vehicles::VehicleRig& rig, campaign::GameSession& session,
              audio::SoundBank* sounds);
    /// The loop playing stops (the next tick starts it again).
    void silence();
    /// The game that played it goes.
    void reset();

private:
    std::unique_ptr<audio::SoundBank::LoopHandle> loop_;
    /// The sound the loop plays; -1: none.
    int sound_ = -1;
};

}  // namespace skynet::app
