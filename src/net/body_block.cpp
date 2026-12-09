// Port of SkyNet.Game/Net/BodyBlock.cs.

#include "net/body_block.h"

#include <cmath>

#include "net/dm_avatar.h"

namespace skynet::net {

Vec3 BodyBlock::separate(const Vec3& before, const Vec3& after,
                         const std::vector<Other>& others,
                         retroeng::physics::CollisionWorld& world,
                         retroeng::physics::SphereBody& body) {
    Vec3 pos = after;
    for (const Other& other : others) {
        if (std::fabs(other.feet.y - pos.y) >= DmAvatar::height) {
            // One stands on the other's head height or above: no side
            // contact.
            continue;
        }

        const float min = radius + other.radius;
        float dx = pos.x - other.feet.x;
        float dz = pos.z - other.feet.z;
        float len = std::hypot(dx, dz);
        if (len >= min) {
            continue;
        }

        if (len < 1e-3f) {
            // Right on top: out the way it came, else along +X.
            dx = before.x - other.feet.x;
            dz = before.z - other.feet.z;
            len = std::hypot(dx, dz);
            if (len < 1e-3f) {
                dx = 1.0f;
                dz = 0.0f;
                len = 1.0f;
            }
        }

        const float dir_x = dx / len;
        const float dir_z = dz / len;
        pos = Vec3{other.feet.x + dir_x * min, pos.y,
                   other.feet.z + dir_z * min};
    }

    if (pos != after && world.overlaps(body, pos, 1.0f)) {
        return Vec3{before.x, after.y, before.z};
    }

    return pos;
}

}  // namespace skynet::net
