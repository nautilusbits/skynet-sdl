#pragma once

// Port of SkyNet.Game/Enemies/RobotNav.cs: the walking robots' nav meshes of one
// map (ROBOT AI IMPROVED): one per body (Enemy::nav_body()), baked from the
// static collision only over the tiles within `reach` of those robots' starts
// and the soldier's (a whole outdoor map takes seconds); bakes are cached
// (NavCache). CLASSIC never builds one.
//
//   robots --group by body--> spots --> NavMesh per body --> NavQuery -->
//   Enemy::steer

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_agent.h"
#include "world/navigation/nav_query.h"

namespace skynet::enemies {

class Enemy;
class Robots;

class RobotNav {
public:
    /// How far round a start the mesh reaches: past DOS's wander (1 200) and
    /// the sight (2 000).
    static constexpr float reach = 2048.0f;

    /// The meshes for `robots` on `world`, round their starts (the dead too: a
    /// map visited again finds its cache) and `extra` spots; cached as
    /// `name`-<body> in `cache_folder` (empty: never).
    static std::shared_ptr<RobotNav> bake(
        retroeng::physics::CollisionWorld& world, const Robots& robots,
        const std::vector<retroeng::Vec3>& extra, const std::string& name,
        const std::string& cache_folder);

    /// The query of `body`'s mesh; null when none was baked for it.
    navigation::NavQuery* query_for(const navigation::NavAgent& body) const;

    /// The meshes (one per body), for the debug view.
    const std::vector<std::shared_ptr<navigation::NavMesh>>& meshes() const {
        return meshes_;
    }

private:
    std::vector<std::pair<navigation::NavAgent, std::unique_ptr<navigation::NavQuery>>>
        queries_;
    std::vector<std::shared_ptr<navigation::NavMesh>> meshes_;
};

}  // namespace skynet::enemies
