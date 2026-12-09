#pragma once

// The other drivers' engines, heard where their vehicles are: the loop the
// campaign plays for the player's own ride (VehicleController::engine_sound:
// careng1 for the jeep, hk2 for the HK), started when he boards and stopped
// when he leaves, dies or goes.

#include <map>
#include <memory>

#include "audio/sound_bank.h"
#include "net/dm_avatar.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

class DmEngines {
public:
    /// Whether the arena is up (nothing runs without one).
    enum class Arena { Up, Away };

    /// The loops follow the bodies. `sounds` null: silent.
    void update(const std::map<int, DmAvatar>& bodies, Arena arena,
                audio::SoundBank* sounds);
    void stop();

private:
    struct Engine {
        missions::VehicleMode mode = missions::VehicleMode::Foot;
        std::unique_ptr<audio::SoundBank::LoopHandle> loop;
    };

    /// By player id.
    std::map<int, Engine> engines_;
};

}  // namespace skynet::net
