#include "gameplay/campaign/map_world.h"

#include <utility>

#include "formats/game_data.h"
#include "formats/map_file.h"
#include "gameplay/campaign/map_states.h"
#include "world/baking/map_block.h"

namespace skynet::campaign {

retroeng::physics::Box MapWorld::MapSource::bounds() const {
    retroeng::physics::Box box = retroeng::physics::Box::empty();
    if (world != nullptr) {
        for (const retroeng::physics::TriangleSource* source : world->sources()) {
            box = box.union_with(source->bounds());
        }
    }
    return box;
}

void MapWorld::MapSource::gather(
    const retroeng::physics::Box& box,
    std::vector<retroeng::physics::Triangle>& into) const {
    if (world != nullptr) {
        world->gather(box, into);
    }
}

MapWorld::MapWorld(std::function<enemies::Robots*()> robots)
    : robot_block_(std::move(robots)) {
    world_.add(source_);
    player_world_.add(source_);
    player_world_.add(robot_block_);
}

void MapWorld::load_terrain(const formats::GameData& data,
                            const formats::MapFile& map, int number) {
    wld_.reset();
    if (map.is_outdoor()) {
        if (auto found = data.load_wld_for(number)) {
            wld_ = std::move(found->first);
        }
    }
}

void MapWorld::build(const formats::GameData& data, const MapState& state,
                     const baking::MapBlock* block) {
    behaviour::LevelBehaviour& behaviour = *state.behaviour;
    const std::function<bool(const formats::MapEntity&)> skip =
        [&behaviour](const formats::MapEntity& entity) {
            return behaviour.is_dynamic(entity);
        };
    LevelCollisionWorld built =
        block != nullptr
            ? LevelCollision::from_block(*block, *state.map, wld(), skip)
            : LevelCollision::build(data, *state.map, wld(), skip);
    // The level alone, before the behaviour's colliders join it: the nav
    // meshes bake from it, as C# StaticWorld.
    auto level = std::make_unique<retroeng::physics::CollisionWorld>();
    if (built.world) {
        for (retroeng::physics::TriangleSource* part : built.world->sources()) {
            level->add(*part);
        }
    }

    auto colliders = std::make_unique<behaviour::DynamicColliders>(
        behaviour.build_colliders(data));
    if (built.world) {
        built.world->add(*colliders);
    }
    level_.reset();
    collision_.reset();
    colliders_ = std::move(colliders);
    collision_ = std::move(built);
    level_ = std::move(level);
    source_.world = collision_->world.get();
}

bool MapWorld::walled(const retroeng::Vec3& from, const retroeng::Vec3& to) {
    const retroeng::Vec3 d = to - from;
    const float len = d.length();
    retroeng::physics::Hit hit;
    return len >= 1.0f && world_.raycast(from, d / len, len - 1.0f, hit);
}

}  // namespace skynet::campaign
