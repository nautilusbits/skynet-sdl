#include "net/chase_camera.h"

#include <cmath>

#include "gameplay/player/player_controller.h"

namespace skynet::net {

using retroeng::Vec3;

namespace {

constexpr float two_pi = 6.28318530718f;

/// `angle` into -pi..pi.
float wrap(float angle) {
    return angle - two_pi * std::round(angle / two_pi);
}

/// The share of a gap an exponential glide closes in `seconds`.
float glide(float seconds, float lag) {
    return 1.0f - std::exp(-seconds / lag);
}

}  // namespace

ChaseCamera::Shot ChaseCamera::step(float seconds, const Target& target,
                                    const Clearance& clear) {
    // A new player or a respawn: straight behind, at the reach the level
    // allows.
    const bool snap =
        !placed_ || retroeng::distance(target.head, head_) > jump;
    head_ = target.head;
    yaw_ = snap ? target.yaw
                : yaw_ + wrap(target.yaw - yaw_) * glide(seconds, turn_lag);
    yaw_ = wrap(yaw_);

    // Pulled in at once (never through a wall), let out gently.
    const Vec3 back = -player::PlayerController::direction(yaw_, pitch);
    const float room = clear(head_, back, target.distance);
    reach_ = snap || room < reach_
                 ? room
                 : reach_ + (room - reach_) * glide(seconds, let_out_lag);
    placed_ = true;

    return Shot{head_ + back * reach_, yaw_, pitch};
}

}  // namespace skynet::net
