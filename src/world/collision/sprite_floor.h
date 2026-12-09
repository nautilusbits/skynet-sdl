#pragma once

// Port of SkyNet.Game/Collision/SpriteFloor.cs: the floor a sprite drawn as a
// model stands on indoors, and an outdoor item on a roof or a beam
// (SpriteRules::foot). The billboard's foot is the record's Y less
// SpriteRules::indoor_sprite_lift, which suits a tall picture but sinks a flat model:
// litter records sit about 8 above the floor, cans about 13. So the model looks
// for the highest face pointing up straight under the record, from `above`
// over it to `reach` under it, and keeps the billboard's foot when there is
// none.
//
//   record *            Y
//          |  <= reach
//   -------+-------- floor -> the model's foot
//   - - - - - - - -  Y - 16 (billboard foot, the fallback)

#include <optional>

#include "retroeng/core/math.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::collision {

/// Which faces SpriteFloor::below stands on.
enum class FloorFaces {
    /// Every face, the ground's too.
    Any,
    /// The placed meshes' alone (owner a MAP offset): not the WLD ground
    /// (owner -1).
    Meshes,
};

/// The floor under an indoor sprite record.
class SpriteFloor {
public:
    /// How far under the record a floor is looked for (twice the billboard
    /// lift: SpriteRules::indoor_sprite_lift is 16).
    static constexpr float reach = 32.0f;
    /// How far over the record a floor still counts (a record placed into the
    /// floor).
    static constexpr float above = 4.0f;

    /// The top of the highest upward face straight under `record` (level axes,
    /// Y up) within the window (`over` above it to `under` below it), of the
    /// `faces` asked; nullopt: none.
    static std::optional<float> below(retroeng::physics::CollisionWorld& world,
                                      const retroeng::Vec3& record,
                                      FloorFaces faces = FloorFaces::Any,
                                      float over = above, float under = reach);
};

}  // namespace skynet::collision
