#include "world/collision/sprite_floor.h"

#include <vector>

#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/intersect.h"

namespace skynet::collision {

std::optional<float> SpriteFloor::below(retroeng::physics::CollisionWorld& world,
                                        const retroeng::Vec3& record,
                                        FloorFaces faces, float over,
                                        float under) {
    const float top = record.y + over;
    const float bottom = record.y - under;
    std::vector<retroeng::physics::Triangle> triangles;
    world.gather(retroeng::physics::Box{
                     retroeng::Vec3{record.x - 0.5f, bottom - 1.0f,
                                    record.z - 0.5f},
                     retroeng::Vec3{record.x + 0.5f, top + 1.0f,
                                    record.z + 0.5f}},
                 triangles);

    const retroeng::Vec3 from{record.x, top + 1.0f, record.z};
    const retroeng::Vec3 down{0.0f, -1.0f, 0.0f};
    std::optional<float> best;
    for (const retroeng::physics::Triangle& triangle : triangles) {
        const bool ground = triangle.owner < 0;
        if ((faces == FloorFaces::Meshes && ground) ||
            triangle.cross().y <= 0.0f) {
            continue;
        }

        float distance = 0.0f;
        if (!retroeng::physics::intersect::ray(from, down, triangle,
                                               distance)) {
            continue;
        }

        const float y = from.y - distance;
        if (y >= bottom && y <= top && (!best.has_value() || y > *best)) {
            best = y;
        }
    }

    return best;
}

}  // namespace skynet::collision
