#pragma once

// The engine's push out of faces, kept finite. RetroEng 1.0.5's
// intersect::closest_point divides 0/0 on a face with two corners in one
// point, and on a long thin face (a 20 x 200000 ledge face) once the compiler
// fuses its products into FMA, as Apple and Android clang do on arm64: the
// region tests then disagree with each other. depenetrate adds that NaN to its
// push, and a body moved by it stays NaN for good.

#include <cmath>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"

namespace skynet::collision {

inline bool finite(const retroeng::Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

/// CollisionWorld::depenetrate; a push that is not finite is none (the next
/// sweep still stops the body at the face).
inline retroeng::Vec3 finite_push(retroeng::physics::CollisionWorld& world,
                                  const retroeng::physics::SphereBody& body,
                                  const retroeng::Vec3& at, float skin,
                                  int rounds = 4) {
    const retroeng::Vec3 push = world.depenetrate(body, at, skin, rounds);
    return finite(push) ? push : retroeng::Vec3::zero();
}

}  // namespace skynet::collision
