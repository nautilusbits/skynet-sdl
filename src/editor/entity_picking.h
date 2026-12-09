#pragma once

// Port of SkyNet.Edit/EntityPicking.cs: what a click in the view can pick on
// one shown map, keyed by MAP file offset: a placed mesh by its collision
// triangles (the block's colliders), a sprite by its billboard's box, and what
// draws nothing of its own (lights, markers, the robots' markers) by a small
// box at its place.

#include <limits>
#include <optional>
#include <set>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "retroeng/physics/height_field.h"
#include "formats/map_file.h"

namespace skynet::baking {
class MapBlock;
}

namespace skynet::editor {

class EntityPicking {
public:
    /// Half the box of an entity picked by its place only.
    static const retroeng::Vec3 point_half;
    /// A robot's box: its marker's place up to about a soldier's height.
    static const retroeng::Vec3 robot_half;

    /// The pick targets of `map`'s entities, the block's colliders and sprites.
    EntityPicking(const formats::MapFile& map,
                  const baking::MapBlock& block);

    /// The targets, in key order.
    const std::vector<retroeng::editor::PickTarget>& targets() const {
        return targets_;
    }

    /// The entity's pick target (its box and triangles); null: it has none.
    const retroeng::editor::PickTarget* target(int offset) const;

    /// The MAP file offset of the nearest entity the ray hits; empty: none.
    std::optional<int> pick(
        const retroeng::editor::PickRay& ray,
        float far = std::numeric_limits<float>::max()) const;

    /// The MAP file offset of the nearest entity the ray hits before the
    /// ground does (`ground`: an outdoor map's collision field; null: no
    /// ground in the way); empty: none.
    std::optional<int> pick(const retroeng::editor::PickRay& ray,
                            const retroeng::physics::HeightField* ground) const;

    /// As pick(ray, ground), the entities in `skip` (the outliner's hidden and
    /// locked ones) not picked: the ray goes through them.
    std::optional<int> pick(const retroeng::editor::PickRay& ray,
                            const retroeng::physics::HeightField* ground,
                            const std::set<int>& skip) const;

    /// Where the ray first meets a mesh's collision or the ground (what a drop
    /// or a placing click lands on; the boxes of sprites, markers and lights
    /// are no surface); empty: nothing.
    std::optional<retroeng::Vec3> surface(
        const retroeng::editor::PickRay& ray,
        const retroeng::physics::HeightField* ground) const;

    /// How far along the ray it first goes under the drawn ground (stepped,
    /// then halved down to a unit); float max: not within `reach`.
    static float ground_distance(const retroeng::editor::PickRay& ray,
                                 const retroeng::physics::HeightField& ground,
                                 float reach = 40000.0f, float step = 32.0f);

private:
    std::vector<retroeng::editor::PickTarget> targets_;
    std::vector<retroeng::editor::PickTarget> mesh_targets_;
};

}  // namespace skynet::editor
