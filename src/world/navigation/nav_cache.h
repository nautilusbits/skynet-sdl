#pragma once

// Port of SkyNet.Game/Navigation/NavCache.cs: baked meshes kept in the game's
// cache folder. Every bake is saved and loaded next time unless the collision
// changed (map, mods) or the bake's settings did.
//
//   <cache>/nav/<name>.nav -- fresh? --> load
//                          -- stale or missing --> bake --> save

#include <memory>
#include <string>

#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_agent.h"

namespace skynet::navigation {

class NavMesh;

class NavCache {
public:
    /// The mesh of `world` for `agent` at `cells`: cached as `name` in
    /// `cache_folder` (empty: never cached).
    static std::shared_ptr<NavMesh> get(
        const std::string& name,
        const retroeng::physics::CollisionWorld& world, const NavAgent& agent,
        const NavBuild& cells, const std::string& cache_folder);

    /// The file a name is cached as: `<cache_folder>/<name>.nav`.
    static std::string path_of(const std::string& cache_folder,
                               const std::string& name);
};

}  // namespace skynet::navigation
