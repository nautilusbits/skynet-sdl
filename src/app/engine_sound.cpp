#include "app/engine_sound.h"

#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"

namespace skynet::app {

namespace {

using campaign::SessionPhase;

}  // namespace

void EngineSound::tick(vehicles::VehicleRig& rig,
                       campaign::GameSession& session,
                       audio::SoundBank* sounds) {
    const int want =
        rig.riding() && session.phase() == SessionPhase::Playing
            ? vehicles::VehicleController::engine_sound(rig.mode())
            : -1;
    if (want != sound_) {
        if (loop_) {
            loop_->stop();
        }
        loop_.reset();
        loop_ = want >= 0 && sounds != nullptr
                    ? sounds->play_loop_3d(want,
                                           session.player().eye_position())
                    : nullptr;
        sound_ = want;
    }

    if (loop_) {
        loop_->set_position(session.player().eye_position());
        // The jeep's engine revs with its speed (PlayMode.cs EngineLoop).
        loop_->set_rate(rig.controller().engine_pitch());
    }
}

void EngineSound::silence() {
    if (!loop_) {
        return;
    }

    loop_->stop();
    loop_.reset();
    sound_ = -1;
}

void EngineSound::reset() {
    silence();
    sound_ = -1;
}

}  // namespace skynet::app
