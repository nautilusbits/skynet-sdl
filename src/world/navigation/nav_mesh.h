#pragma once

// Port of SkyNet.Game/Navigation/NavMesh.cs: where one agent type can walk on a
// map: polygons baked from the map's static collision (movers and doors stay
// out: they are dynamic). Query it through a NavQuery.
//
//   CollisionWorld --build--> NavMesh --save/load--> file (versioned, source
//                                                    hash)
//                                |
//                                +--> NavQuery: nearest, find_path, raycast
//
// Nothing in this header is a Recast/Detour type: the Detour mesh is behind
// nav_recast.h (NavQuery's own header).

#include <cstdint>
#include <memory>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_agent.h"

namespace skynet::navigation {

/// The Detour mesh an owner keeps alive (nav_recast.h): the one place a Detour
/// type is named.
struct NavDetourMesh;

class NavMesh {
public:
    /// "NAVM" and the layout's version: a change of either makes old files
    /// stale.
    static constexpr std::uint32_t magic = 0x4D56414E;
    static constexpr std::uint32_t version = 13;

    NavMesh(std::shared_ptr<NavDetourMesh> detour, NavAgent agent,
            NavBuild settings, std::uint64_t source);
    ~NavMesh();

    NavMesh(const NavMesh&) = delete;
    NavMesh& operator=(const NavMesh&) = delete;

    const NavAgent& agent() const { return agent_; }
    const NavBuild& settings() const { return settings_; }
    /// The hash of the collision it was baked from (hash()).
    std::uint64_t source() const { return source_; }

    /// Bakes `world`'s triangles for `agent`. Both sides of a triangle
    /// collide, so a face turned down counts as its upturned twin.
    static std::shared_ptr<NavMesh> build(const retroeng::physics::CollisionWorld& world,
                                         const NavAgent& agent,
                                         const NavBuild& settings);

    /// The hash a mesh baked from `world` now carries as source().
    static std::uint64_t hash(const retroeng::physics::CollisionWorld& world);

    /// Baked from this world, for this agent, at these settings: not stale.
    bool is_for(const retroeng::physics::CollisionWorld& world,
                const NavAgent& agent, const NavBuild& settings) const;

    /// Writes the mesh to `path`; false when the file does not open.
    bool save(const std::string& path) const;

    /// A saved mesh; null when the file holds none of this version.
    static std::shared_ptr<NavMesh> load(const std::string& path);

    /// Every polygon's corners, for a debug view.
    std::vector<std::vector<retroeng::Vec3>> outlines() const;

    /// A baked one-way link: where the walk leaves, where it lands.
    using Link = std::pair<retroeng::Vec3, retroeng::Vec3>;

    /// The one-way links baked in (drops off ledges, climbs onto them).
    std::vector<Link> drops() const;

    /// A baked link (a drop, a climb) runs from within `slack` of `from` to
    /// within it of `to` (a path's leg off a ledge).
    bool is_link(const retroeng::Vec3& from, const retroeng::Vec3& to,
                 float slack) const;

    /// The Detour mesh (NavQuery's; nothing else should touch it).
    const std::shared_ptr<NavDetourMesh>& detour() const { return detour_; }

private:
    std::shared_ptr<NavDetourMesh> detour_;
    NavAgent agent_;
    NavBuild settings_;
    std::uint64_t source_ = 0;
    /// The drop links by their start's cell (drop_cell across).
    std::map<std::pair<int, int>, std::vector<Link>> drops_by_cell_;
};

}  // namespace skynet::navigation
