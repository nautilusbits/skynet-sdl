#pragma once

// Port of SkyNet.Game/Net/BodyBlock.cs: the players' bodies block each other
// in a deathmatch (the owner's rule; DOS has no bots and the Godot port let
// bodies pass): each body is an upright capsule of radius across and
// DmAvatar::height tall on its feet (a driver the vehicle's sphere), and a
// move that ends inside another is pushed out sideways to the touching
// distance. A push that would put the body into the level is not taken: the
// body keeps its place across (it may still fall or climb). Bots (on the
// server, against every other living player) and each machine's own soldier
// (against the other players' avatars) are separated after their controller's
// step.

#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"

namespace skynet::net {

using retroeng::Vec3;

class BodyBlock {
public:
    /// A body's half width (the Godot port's 22-unit player capsule).
    static constexpr float radius = 22.0f;

    /// Another body: its feet and half width.
    struct Other {
        Vec3 feet;
        float radius = 0.0f;
    };

    /// Where a body that moved from `before` to `after` may stand, given the
    /// other bodies.
    static Vec3 separate(const Vec3& before, const Vec3& after,
                         const std::vector<Other>& others,
                         retroeng::physics::CollisionWorld& world,
                         retroeng::physics::SphereBody& body);
};

}  // namespace skynet::net
