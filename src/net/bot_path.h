#pragma once

// A bot's way on the arena's nav mesh: the corners ahead of it, the polygons it
// cannot walk.
//
//   bot ─► c1 ─► c2 ─► goal      repath: goal moved, repath_every passed,
//                                off the leg, stuck

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "net/bot_self.h"
#include "retroeng/core/math.h"
#include "world/navigation/nav_mesh.h"
#include "world/navigation/nav_query.h"

namespace skynet::net {

class BotPath {
public:
    /// Polygons a walk's path search expands at most (a chase after a target
    /// on a roof).
    static constexpr int walk_nodes = 3000;

    /// `nav`: the arena's mesh for the bots; null: straight at the goal (the
    /// Godot port's way).
    BotPath(const BotSelf& self,
            std::shared_ptr<const navigation::NavMesh> nav);

    BotPath(const BotPath&) = delete;
    BotPath& operator=(const BotPath&) = delete;

    /// The mesh's queries; null: no mesh.
    navigation::NavQuery* query() const { return nav_.get(); }
    /// Polygons the bot found it cannot walk (they are the map's): its paths go
    /// round them.
    std::vector<std::uint64_t>& blocked() { return blocked_; }

    /// The corners still ahead (empty: none, or no mesh).
    std::vector<retroeng::Vec3> ahead() const;

    /// The direction over the ground to walk to get to `dest`.
    retroeng::Vec3 toward(const retroeng::Vec3& dest, float dt);

    /// The path starts afresh.
    void forget();
    /// A new path is asked for at the next step.
    void replan() { repath_t_ = 0.0f; }

    /// On a climb link's leg (up onto a ledge within the step-up): walked,
    /// never jumped, for in the air the body does not step up.
    bool climbing() const;
    /// Just past a ledge (a drop link's start: the leg falls more than a step),
    /// headed for a landing farther than a walk off carries the body: time to
    /// jump.
    bool jump_off() const;

private:
    retroeng::Vec3 next_corner(const retroeng::Vec3& dest, float dt);
    bool off_leg(const retroeng::Vec3& p) const;
    /// The next corner lies over `p` by more than corner_rise while the last
    /// one does not: the bot is on the flight, a turn below the next.
    bool overhead(const retroeng::Vec3& p) const;

    const BotSelf& self_;
    std::unique_ptr<navigation::NavQuery> nav_;
    std::vector<std::uint64_t> blocked_;
    std::vector<retroeng::Vec3> corners_;
    /// The corner walked to.
    int corner_ = 0;
    /// Where the path leads.
    std::optional<retroeng::Vec3> path_to_;
    /// When to ask again.
    float repath_t_ = 0.0f;
};

}  // namespace skynet::net
