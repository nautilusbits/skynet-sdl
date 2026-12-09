// Port of SkyNet.Game/Enemies/RobotNav.cs: one nav mesh per robot body, round
// the robots' starts (see robot_nav.h).

#include "gameplay/enemies/robot_nav.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/navigation/nav_agents.h"
#include "world/navigation/nav_cache.h"
#include "retroeng/core/log.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::enemies {

namespace {

using retroeng::Vec2;
using retroeng::Vec3;
using navigation::NavAgent;

Vec2 flat(const Vec3& v) { return Vec2{v.x, v.z}; }

/// The name a body's mesh is cached as: walker, terminator or big.
const char* name_of(const NavAgent& body) {
    if (body == navigation::nav_agents::terminator()) {
        return "terminator";
    }
    if (body == navigation::nav_agents::big_walker()) {
        return "big";
    }
    return "walker";
}

}  // namespace

std::shared_ptr<RobotNav> RobotNav::bake(
    retroeng::physics::CollisionWorld& world, const Robots& robots,
    const std::vector<Vec3>& extra, const std::string& name,
    const std::string& cache_folder) {
    auto nav = std::make_shared<RobotNav>();

    std::vector<Vec2> more;
    more.reserve(extra.size());
    for (const Vec3& spot : extra) {
        more.push_back(flat(spot));
    }

    // The robots' starts by body, in the order the bodies first appear.
    std::vector<std::pair<NavAgent, std::vector<Vec2>>> groups;
    for (const std::unique_ptr<Enemy>& robot : robots.all()) {
        if (!robot || !robot->alive()) {
            continue;
        }
        const NavAgent* body = robot->nav_body();
        if (body == nullptr) {
            continue;
        }

        auto found = std::find_if(
            groups.begin(), groups.end(),
            [body](const std::pair<NavAgent, std::vector<Vec2>>& group) {
                return group.first == *body;
            });
        if (found == groups.end()) {
            groups.emplace_back(*body, std::vector<Vec2>{});
            found = groups.end() - 1;
        }
        found->second.push_back(flat(robot->position()));
    }

    retroeng::Log::info(
        "Nav", std::to_string(groups.size()) + " bod(ies) over " +
                   std::to_string(robots.all().size()) + " robots" +
                   (name.empty() ? std::string() : " (" + name + ")"));

    for (const auto& [body, starts] : groups) {
        std::vector<Vec2> spots = starts;
        spots.insert(spots.end(), more.begin(), more.end());
        std::sort(spots.begin(), spots.end(),
                  [](const Vec2& a, const Vec2& b) {
                      return a.x < b.x || (a.x == b.x && a.y < b.y);
                  });
        spots.erase(std::unique(spots.begin(), spots.end(),
                                [](const Vec2& a, const Vec2& b) {
                                    return a.x == b.x && a.y == b.y;
                                }),
                    spots.end());

        const navigation::NavBuild& base =
            body == navigation::nav_agents::big_walker()
                ? navigation::nav_agents::big_cells()
                : navigation::nav_agents::soldier_cells();
        const navigation::NavBuild cells = base.around(spots, reach);
        const std::string body_name =
            name.empty() ? std::string() : name + "-" + name_of(body);
        std::shared_ptr<navigation::NavMesh> mesh =
            navigation::NavCache::get(body_name, world, body, cells,
                                      cache_folder);
        if (!mesh) {
            retroeng::Log::warn("Nav", body_name + ": no mesh (the bake found "
                                "nothing to walk on)");
            continue;
        }
        nav->queries_.emplace_back(
            body, std::make_unique<navigation::NavQuery>(mesh));
        nav->meshes_.push_back(std::move(mesh));
    }

    return nav;
}

navigation::NavQuery* RobotNav::query_for(const NavAgent& body) const {
    for (const auto& [held, query] : queries_) {
        if (held == body) {
            return query.get();
        }
    }
    return nullptr;
}

}  // namespace skynet::enemies
