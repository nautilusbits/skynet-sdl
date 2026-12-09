#pragma once

// Port of SkyNet.Game/Player/PlayerStart.cs: where the soldier starts on a map,
// as the Godot port places him (main.gd _place_player). The feet sit at marker
// 0's Y + 0x10 (the MAP data's floor level), the body faces the nearest marker
// 1, is lifted out of the terrain, and is nudged out of any prop the marker
// sits in.
//
// Positions are in the level's axes (DOS (x, y, z) -> (x, -y, -z)); yaw is in
// radians about +Y, 0 looking -Z.

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"

namespace skynet::formats {
class MapFile;
class WldTerrain;
}  // namespace skynet::formats

namespace skynet {

/// Where the soldier starts: the feet, the yaw, and whether a start marker was
/// found (when not, the feet are above the middle of the map's meshes).
struct PlayerStartPosition {
    retroeng::Vec3 feet;
    float yaw = 0.0f;
    bool found = false;
};

class PlayerStart {
public:
    /// The Godot port's lift over the ground when a marker lies under it.
    static constexpr float ground_lift = 4.0f;

    /// The map's own start: marker 0, facing marker 1, lifted out of `wld`.
    /// Without marker 0, the lowest spawn set from 10 (MAP.251).
    static PlayerStartPosition find(const formats::MapFile& map,
                                    const formats::WldTerrain* wld);

    /// Arriving through a doorway (PlrSetPosMarker, FUN_00121f72): the first
    /// marker of type `marker_set`, facing the nearest marker of type
    /// `marker_set + 1`. A set at or below 0, or one the map lacks, is the
    /// map's own start.
    static PlayerStartPosition find(const formats::MapFile& map,
                                    const formats::WldTerrain* wld,
                                    int marker_set);

    /// The nearest spot to `feet` where the body stands free (the Godot port's
    /// _find_clear_spawn): rings out to 640 units, each spot in sight of the
    /// marker at body height and with a floor under it. Returns `feet` when
    /// every spot fails.
    static retroeng::Vec3 clear(retroeng::physics::CollisionWorld& world,
                                const retroeng::physics::SphereBody& body,
                                const retroeng::Vec3& feet);

    /// The feet on a floor, a face that looks up, at most 0x4B + 0x10 over
    /// them (not a ceiling's back: MAP.286's start), pushed out of the
    /// walls there (#90): DOS's foot init (v1.01 FUN_0012c02f) looks for the
    /// floor from 0x4B over the marker, so a marker just under a ramp stands
    /// on it. Returns `feet` when there is none or the body does not fit.
    static retroeng::Vec3 raise(retroeng::physics::CollisionWorld& world,
                                const retroeng::physics::SphereBody& body,
                                const retroeng::Vec3& feet);

    /// The feet on the floor under them (DOS's foot init, v1.01
    /// FUN_0012c02f): the soldier arrives standing, no drop, no landing.
    /// Returns `feet` when there is no floor under them.
    static retroeng::Vec3 ground(retroeng::physics::CollisionWorld& world,
                                 const retroeng::physics::SphereBody& body,
                                 const retroeng::Vec3& feet);
};

}  // namespace skynet
