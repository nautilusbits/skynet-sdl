#pragma once

// Port of SkyNet.Game/Net/DmNav.cs: the bots' nav meshes of a deathmatch arena,
// baked from the map's static collision over the arena's spots (spawns, items,
// vehicles) and a margin round them, one for the soldier and one for the jeep;
// bakes are cached (NavCache: nav/<game>-MAP.605.nav and -jeep.nav).

#include <memory>
#include <string>
#include <vector>

#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_agent.h"
#include "world/navigation/nav_mesh.h"
#include "net/bot_ride.h"
#include "net/dm_state.h"

namespace skynet::campaign {
class GameSession;
}  // namespace skynet::campaign

namespace skynet::net {

class DmArena;

class DmNav {
public:
    /// How far round the arena's spots the mesh reaches.
    static constexpr float margin = 2048.0f;

    /// The bots' mesh (nav_agents::bot: the soldier with room to spare) of
    /// the session's current map; null before a map is in.
    static std::shared_ptr<navigation::NavMesh> soldier_mesh(
        campaign::GameSession& session, const std::string& cache_folder);

    /// The jeep's mesh (only needed when a jeep is parked).
    static std::shared_ptr<navigation::NavMesh> jeep_mesh(
        campaign::GameSession& session, const std::string& cache_folder);

    /// What bots need to drive on the session's map: the jeep's mesh when a
    /// jeep is parked among `vehicles` (none: no jeep, no mesh) and the HK's
    /// ceiling.
    static BotRides rides(campaign::GameSession& session,
                          const std::vector<DmVehicle>& vehicles,
                          const std::string& cache_folder);

    /// `cells` over the arena's spots and the margin; the whole map when it has
    /// none.
    static navigation::NavBuild cells(const DmArena& arena,
                                      const navigation::NavBuild& base);

    /// The name a mesh of `map` is cached as: "skynet-MAP.605".
    static std::string name_of(campaign::GameSession& session);
};

}  // namespace skynet::net
