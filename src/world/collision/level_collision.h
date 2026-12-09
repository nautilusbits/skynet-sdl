#pragma once

// Port of SkyNet.Game/Collision/LevelCollision.cs: the collision world of one
// map, in the level's axes (DOS (x, y, z) -> (x, -y, -z)):
//  - outdoors, the whole WLD heightfield, split NW-SE exactly as Terrain draws
//    it and WldTerrain::height_at computes it;
//  - every placed variant-1 mesh (frame 0, both sides), as the Godot port gives
//    every static mesh its trimesh shape (level_loader.gd, main.gd
//    _bake_entity_collision). Movers and destructibles collide where they
//    stand; door leaves as AABB boxes, moving bodies and wrecks wait for the
//    entity logic.
// Triangle owners are the map record's file offset (-1 for the ground).
// Needs no renderer, so a headless walk test can build it.
//
// The C# CollisionWorld does not own its triangle sources; this port's result
// owns the HeightField and TriangleGrid it added, so they live as long as the
// world does.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/height_field.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"

namespace skynet::formats {
class GameData;
class Model3D;
}  // namespace skynet::formats

namespace skynet::baking {
class MapBlock;
}  // namespace skynet::baking

namespace skynet {

/// What a build took in: meshes placed, their triangles, the models that did
/// not load.
struct LevelCollisionStats {
    int meshes = 0;
    int triangles = 0;
    std::vector<std::string> missing;
};

/// A built map world and the sources it was given.
struct LevelCollisionWorld {
    /// The ground, when the map is outdoor.
    std::unique_ptr<retroeng::physics::HeightField> ground;
    /// The placed meshes, when any triangle survived.
    std::unique_ptr<retroeng::physics::TriangleGrid> grid;
    /// The world to query; declared after the sources so it is destroyed
    /// first.
    std::unique_ptr<retroeng::physics::CollisionWorld> world;
    LevelCollisionStats stats;
};

/// A loaded map and its world.
struct LevelCollisionLoad {
    formats::MapFile map;
    std::optional<formats::WldTerrain> wld;
    LevelCollisionWorld collision;
};

class LevelCollision {
public:
    static constexpr float grid_cell = 256.0f;

    /// The ground as a heightfield in world axes: corner (col, row) at
    /// x = col*256, z = row*256 - 65536 (row 0 north).
    static retroeng::physics::HeightField ground(
        const formats::WldTerrain& wld);

    /// Builds the world of MAP.<number>; nullopt when the map is missing.
    static std::optional<LevelCollisionLoad> load(
        const formats::GameData& data, int number);

    /// The world of a parsed map: its ground (when given) and its placed
    /// meshes.
    /// `skip` leaves records out of the static grid (the behaviour's movable
    /// and breakable meshes, which collide through Behaviour.DynamicColliders).
    static LevelCollisionWorld build(
        const formats::GameData& data, const formats::MapFile& map,
        const formats::WldTerrain* wld,
        const std::function<bool(const formats::MapEntity&)>& skip = {});

    /// The world of a baked map: its ground (when given) and the block's
    /// triangles, the records `skip` says left out, as build() gives it from
    /// the raw files.
    static LevelCollisionWorld from_block(
        const baking::MapBlock& block, const formats::MapFile& map,
        const formats::WldTerrain* wld,
        const std::function<bool(const formats::MapEntity&)>& skip = {});

    /// The placement Level::build_models draws with (DOS FUN_0014e100 in Y-up
    /// axes).
    static retroeng::Mat4 placement(const formats::MapEntity& entity);

    /// A model's frame-0 triangles in its own Y-up axes.
    static std::vector<std::array<retroeng::Vec3, 3>> faces(
        const formats::Model3D& model);
};

}  // namespace skynet
