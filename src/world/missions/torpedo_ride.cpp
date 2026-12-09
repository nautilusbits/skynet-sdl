// Port of SkyNet.Game/Campaign/TorpedoRide.cs.

#include "world/missions/torpedo_ride.h"

#include <cmath>

namespace skynet::missions {

bool TorpedoRide::step(float dt, const retroeng::Vec3& feet,
                       const retroeng::Vec3& eye, float yaw,
                       bool& start_sound) {
    start_sound = false;
    switch (phase_) {
        case RidePhase::Armed:
            view_ = eye;
            direction_ = retroeng::Vec3(-std::sin(yaw), 0.0f, -std::cos(yaw));
            roll_ = 0.0f;
            phase_ = RidePhase::Swim;
            start_sound = true;
            return false;
        case RidePhase::Swim:
            view_ += direction_ * (speed * dt);
            roll_ = std::fmod(roll_ + roll_rate * dt, 6.283185307179586f);
            if (retroeng::distance(view_, feet) >= reach) {
                phase_ = RidePhase::Out;
                return true;
            }
            return false;
        default:
            return false;
    }
}

}  // namespace skynet::missions
