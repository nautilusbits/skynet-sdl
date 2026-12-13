#include "gameplay/weapons/projectile.h"

#include <algorithm>
#include <cmath>

namespace skynet::weapons {

bool Projectile::spent(const retroeng::Vec3& launch, const retroeng::Vec3& at,
                       float age, float range) {
    if (age >= max_flight) {
        return true;
    }

    const float x = std::fabs(at.x - launch.x);
    const float y = std::fabs(at.y - launch.y);
    const float z = std::fabs(at.z - launch.z);
    const float largest = std::max(x, std::max(y, z));
    return largest + (x + y + z - largest) / 4.0f > range;
}

retroeng::Vec3 Projectile::steer(const retroeng::Vec3& at,
                                 const retroeng::Vec3& velocity,
                                 const retroeng::Vec3& target, float dt) {
    constexpr float still = 1e-3f;
    constexpr float parallel = 1e-6f;
    const float speed = velocity.length();
    if (speed < still) {
        return velocity;
    }

    // Half the time to the target, and where the rocket will be by then.
    const float half =
        std::clamp(retroeng::distance(target, at) / speed * 0.5f,
                   steer_look_min, steer_look_max);
    const retroeng::Vec3 want = target - (at + velocity * half);
    const retroeng::Vec3 heading = velocity / speed;
    const retroeng::Vec3 axis = retroeng::cross(heading, want);
    if (axis.length_squared() < parallel) {
        return velocity;
    }

    // Turn the heading about the axis (Rodrigues; the axis is square to it).
    const float cosine =
        std::clamp(retroeng::dot(heading, retroeng::normalize(want)), -1.0f, 1.0f);
    const float turn = std::min(std::acos(cosine) / half, steer_rate) * dt;
    const retroeng::Vec3 k = retroeng::normalize(axis);
    const retroeng::Vec3 turned = heading * std::cos(turn) +
                                  retroeng::cross(k, heading) * std::sin(turn);
    return turned * speed;
}

Projectile::BounceOutcome Projectile::bounce(const retroeng::Vec3& velocity,
                                             const retroeng::Vec3& normal,
                                             retroeng::Vec3& bounced) {
    // Vector3.Reflect(v, n) = v - 2 (v . n) n, then scaled by the keep.
    bounced = (velocity - normal * (2.0f * retroeng::dot(velocity, normal))) *
              bounce_keep;
    const float speed = bounced.length();
    if (speed < bounce_dead_speed ||
        (speed <= bounce_rest_speed && normal.y >= bounce_floor_up)) {
        return BounceOutcome::Detonate;
    }
    return BounceOutcome::Bounce;
}

}  // namespace skynet::weapons
