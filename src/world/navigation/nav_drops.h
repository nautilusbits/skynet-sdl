#pragma once

// Port of SkyNet.Game/Navigation/NavDrops.cs: one-way links at the mesh's open
// edges: drops (a roof's rim, a deck's side: the soldier walks off and lands on
// walkable mesh below, unhurt) and climbs (a floor right below the edge, within
// his step-up: he walks up onto it). Found on a first bake, added on the second.
//
//   open edge ── sample every spacing ─► out along the edge's normal by outward[k]
//        │                                  │ clear at the chest (no wall)?
//        │                                  ▼
//        └────── drop: step_height < floor below <= max_drop, on the mesh ─► link (edge → floor)
//
// Generic: no map's spots are named; a link closer than spacing to one kept is
// not added. Like nav_recast.h, it names Detour only by a forward declaration.

#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_agent.h"

class dtNavMesh;

namespace skynet::navigation::nav_drops {

/// A link's two ends: where the walk leaves, where it lands.
using Link = std::pair<retroeng::Vec3, retroeng::Vec3>;

/// The drops and climbs of `nav` for `agent`, probed in `world`.
std::vector<Link> find(const dtNavMesh& nav, const NavAgent& agent,
                       const retroeng::physics::CollisionWorld& world);

}  // namespace skynet::navigation::nav_drops
