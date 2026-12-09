#pragma once

// Port of SkyNet.Game/Navigation/NavAgents.cs: the game's agent types and how
// fine each is baked.

#include "world/navigation/nav_agent.h"

namespace skynet::navigation::nav_agents {

/// The soldier's body (PlayerController): the bots on foot.
const NavAgent& soldier();

/// A deathmatch bot on foot: the soldier with room to spare (the other bodies
/// block it at net::BodyBlock::radius, and on MAP.605 a soldier-sized mesh runs
/// under the overpass's edge, where his stacked spheres touch the slab, and
/// hugs posts he catches on).
const NavAgent& bot();
inline constexpr float bot_radius = 22.0f;
inline constexpr float bot_height = 96.0f;

/// The highest walk-off that lands unhurt: DOS hurts a landing over 396 u/s,
/// reached after (396² / 2·392) = 200 u of fall; 10 u spare.
float safe_drop();

/// Half the soldier's radius across, a 20th of his step up.
const NavBuild& soldier_cells();

/// The jeep a bot drives (VehicleController): its hull's half width and a
/// margin for its turns, a low step (a ledge stalls it on the slope it makes)
/// and a gentle slope.
const NavAgent& jeep();

/// The jeep's cells: twice the soldier's across.
const NavBuild& jeep_cells();

/// The walking robots (ROBOT AI IMPROVED, RobotNav), grouped by body: the small
/// ones (raptor, man tank), the terminators (a higher step, a steeper slope) and
/// the big ones (t-rex legs, spider, heavy tank). Steps and slopes are Enemy's;
/// the radius is about where its shoulder probes run.
const NavAgent& walker();
const NavAgent& terminator();
const NavAgent& big_walker();

/// The big walkers' cells: twice the soldier's across (a quarter of the bake).
const NavBuild& big_cells();

}  // namespace skynet::navigation::nav_agents
