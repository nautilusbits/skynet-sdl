#include "net/dm_engines.h"

#include <utility>

#include "gameplay/vehicles/vehicle_controller.h"

namespace skynet::net {

using missions::VehicleMode;

void DmEngines::update(const std::map<int, DmAvatar>& bodies, Arena arena,
                       audio::SoundBank* sounds) {
    for (const auto& [id, avatar] : bodies) {
        const VehicleMode mode = arena == Arena::Up && avatar.is_alive
                                     ? avatar.vehicle()
                                     : VehicleMode::Foot;
        const auto had = engines_.find(id);
        if (had != engines_.end() && had->second.mode != mode) {
            had->second.loop->stop();
            engines_.erase(had);
        }

        if (engines_.count(id) == 0) {
            const int sound = vehicles::VehicleController::engine_sound(mode);
            if (sound >= 0 && sounds != nullptr) {
                if (std::unique_ptr<audio::SoundBank::LoopHandle> loop =
                        sounds->play_loop_3d(sound, avatar.centre())) {
                    Engine engine;
                    engine.mode = mode;
                    engine.loop = std::move(loop);
                    engines_[id] = std::move(engine);
                }
            }
        }

        const auto found = engines_.find(id);
        if (found != engines_.end()) {
            found->second.loop->set_position(avatar.centre());
        }
    }

    for (auto it = engines_.begin(); it != engines_.end();) {
        if (bodies.count(it->first) == 0) {
            it->second.loop->stop();
            it = engines_.erase(it);
        } else {
            ++it;
        }
    }
}

void DmEngines::stop() {
    for (auto& [id, engine] : engines_) {
        (void)id;
        engine.loop->stop();
    }
    engines_.clear();
}

}  // namespace skynet::net
