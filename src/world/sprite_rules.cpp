#include "world/sprite_rules.h"

#include <algorithm>
#include <optional>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "world/collision/sprite_floor.h"

namespace skynet {

const std::unordered_set<int>& SpriteRules::items() {
    static const std::unordered_set<int> items = {
        25600, 25601, 25602, 25603, 25604, 25605, 25606, 25607, 25608, 25609,
        25611, 25612, 25613, 25614, 25615, 25728, 25729, 25731, 25733, 25734,
        25735, 25736, 25737, 25738, 27392, 27393, 27394, 27395, 27399, 27400,
        27401, 27402, 27405, 27406,
    };
    return items;
}

bool SpriteRules::is_item(int sprite_index) {
    return items().count(sprite_index) != 0;
}

float SpriteRules::foot(const formats::MapEntity& e,
                        const formats::WldTerrain* ground,
                        retroeng::physics::CollisionWorld* meshes) {
    const float record = static_cast<float>(-e.y) - SpriteRules::indoor_sprite_lift;
    if (ground == nullptr) {
        return record;
    }

    const float terrain = static_cast<float>(ground->height_at(
        static_cast<double>(e.x), static_cast<double>(e.z)));
    if (!is_item(e.sprite_index)) {
        return terrain;
    }

    // On a roof or a beam: its top; else the record's height, never under the
    // ground.
    std::optional<float> top;
    if (meshes != nullptr) {
        const retroeng::Vec3 at{static_cast<float>(e.x),
                                static_cast<float>(-e.y),
                                static_cast<float>(-e.z)};
        top = collision::SpriteFloor::below(*meshes, at,
                                            collision::FloorFaces::Meshes);
    }
    return top.value_or(std::max(terrain, record));
}

}  // namespace skynet
