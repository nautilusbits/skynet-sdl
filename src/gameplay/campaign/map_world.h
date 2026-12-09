#pragma once

// The collision worlds of the map being played; their content follows the map,
// the worlds stay (the player and the weapons keep them).

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "formats/wld_terrain.h"
#include "gameplay/enemies/robot_colliders.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "world/behaviour/dynamic_colliders.h"
#include "world/collision/level_collision.h"

namespace skynet::baking {
class MapBlock;
}

namespace skynet::formats {
class GameData;
class MapFile;
}  // namespace skynet::formats

namespace skynet::campaign {

struct MapState;

class MapWorld {
public:
    /// `robots`: the session's robots now (null: none).
    explicit MapWorld(std::function<enemies::Robots*()> robots);

    MapWorld(const MapWorld&) = delete;
    MapWorld& operator=(const MapWorld&) = delete;

    /// The map's ground (outdoors; none indoors).
    void load_terrain(const formats::GameData& data,
                      const formats::MapFile& map, int number);
    /// The map's walls and movers; `block`: its baked block (null: built from
    /// the raw files).
    void build(const formats::GameData& data, const MapState& state,
               const baking::MapBlock* block);

    const formats::WldTerrain* wld() const noexcept {
        return wld_ ? &*wld_ : nullptr;
    }
    /// The world the player and the weapons collide with.
    retroeng::physics::CollisionWorld& world() noexcept { return world_; }
    /// The level alone (no doors, movers or robots): what the walkers' and
    /// the bots' nav meshes bake from; null before a map is in.
    retroeng::physics::CollisionWorld* level() const noexcept {
        return level_.get();
    }
    /// world() plus the live robots: what the soldier and his vehicle move in.
    retroeng::physics::CollisionWorld& player_world() noexcept {
        return player_world_;
    }
    enemies::RobotColliders& robot_block() noexcept { return robot_block_; }

    /// Whether the map's walls stand between two points (the sound bank's
    /// muffling).
    bool walled(const retroeng::Vec3& from, const retroeng::Vec3& to);

private:
    /// The current map's colliders behind one source the player and the weapons
    /// keep.
    class MapSource : public retroeng::physics::TriangleSource {
    public:
        retroeng::physics::CollisionWorld* world = nullptr;

        retroeng::physics::Box bounds() const override;
        void gather(const retroeng::physics::Box& box,
                    std::vector<retroeng::physics::Triangle>& into) const
            override;
    };

    MapSource source_;
    retroeng::physics::CollisionWorld world_;
    enemies::RobotColliders robot_block_;
    retroeng::physics::CollisionWorld player_world_;
    // `collision_` is replaced on every entry, and `colliders_` outlives the
    // world that gathers it.
    std::unique_ptr<behaviour::DynamicColliders> colliders_;
    std::optional<LevelCollisionWorld> collision_;
    /// The level's sources of collision_ alone (C# StaticWorld).
    std::unique_ptr<retroeng::physics::CollisionWorld> level_;
    std::optional<formats::WldTerrain> wld_;
};

}  // namespace skynet::campaign
