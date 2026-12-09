#pragma once

// Port of SkyNet.Game/SpriteRules.cs: which map sprites are pickups, and
// where a sprite stands.

#include <unordered_set>

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::formats {
struct MapEntity;
class WldTerrain;
}

namespace skynet {

class SpriteRules {
public:
    /// World units per sprite texel: scenery, and the item banks (200, 201, 214)
    /// at 1:1.
    static constexpr float sprite_scale = 1.0f;
    static constexpr float item_scale = 1.0f;
    /// Indoors a sprite's record Y sits this far above the floor.
    static constexpr float indoor_sprite_lift = 16.0f;

    /// The sprite indices (bank << 7 | record) of the SKYNET.EXE item table
    /// (v1.00 VA 0x35800, 32-byte records, sprite first): FUN_0011d600 gives
    /// exactly these act 0xFD at map start. The weapon/equipment banks 200, 201,
    /// 214 hold records the table leaves out; those stay scenery.
    static const std::unordered_set<int>& items();

    static bool is_item(int sprite_index);

    /// The level Y a map sprite's foot stands at. Indoors (`ground` null) the
    /// record is SpriteRules::indoor_sprite_lift over its foot. Outdoors scenery
    /// stands on the terrain; an item (is_item) keeps its record's height when
    /// that is above the terrain: items lie on roofs, ruins and beams (#21),
    /// and the ones on the ground sit 0-23 over it. An item over a mesh's top
    /// stands on it (SpriteFloor::below, the ground left out, in `meshes`): a
    /// record is about half its picture over the surface (an ammo box 4-7, a
    /// medkit 18-21), so a flat item 16 under it sank into a girder.
    ///
    ///   record *          roof item: foot = the mesh top under the record
    ///   -------+-- roof   (none within the reach: record - 16)
    ///   ~~~~~~~~~~~ terrain: the foot of a record lower than 16 over it
    static float foot(const formats::MapEntity& e,
                      const formats::WldTerrain* ground,
                      retroeng::physics::CollisionWorld* meshes);
};

}  // namespace skynet
