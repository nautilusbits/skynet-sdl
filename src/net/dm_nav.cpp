// Port of SkyNet.Game/Net/DmNav.cs: the arena's nav meshes for the bots (see
// dm_nav.h).

#include "net/dm_nav.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "retroeng/core/log.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/navigation/nav_agents.h"
#include "world/navigation/nav_cache.h"
#include "net/dm_arena.h"
#include "gameplay/vehicles/vehicle_controller.h"

namespace skynet::net {

namespace {

/// The arena's spots, flat (x, z).
std::vector<retroeng::Vec2> spots_of(const DmArena& arena) {
    std::vector<retroeng::Vec2> spots;
    const auto add = [&spots](const retroeng::Vec3& at) {
        spots.push_back(retroeng::Vec2{at.x, at.z});
    };
    for (const DmSpawn& spawn : arena.spawns) {
        add(spawn.feet);
    }
    for (const retroeng::Vec3& item : arena.item_spots) {
        add(item);
    }
    for (const retroeng::Vec3& jeep : arena.jeep_spots) {
        add(jeep);
    }
    for (const retroeng::Vec3& hk : arena.hk_spots) {
        add(hk);
    }
    return spots;
}

}  // namespace

navigation::NavBuild DmNav::cells(const DmArena& arena,
                                  const navigation::NavBuild& base) {
    const std::vector<retroeng::Vec2> spots = spots_of(arena);
    if (spots.empty()) {
        return base;
    }

    float low_x = spots.front().x;
    float high_x = low_x;
    float low_z = spots.front().y;
    float high_z = low_z;
    for (const retroeng::Vec2& spot : spots) {
        low_x = std::min(low_x, spot.x);
        high_x = std::max(high_x, spot.x);
        low_z = std::min(low_z, spot.y);
        high_z = std::max(high_z, spot.y);
    }

    navigation::NavBuild out = base;
    out.area_min =
        retroeng::Vec2{low_x - margin, low_z - margin};
    out.area_max =
        retroeng::Vec2{high_x + margin, high_z + margin};
    return out;
}

std::string DmNav::name_of(campaign::GameSession& session) {
    char label[32];
    std::snprintf(label, sizeof(label), "%s-MAP.%03d",
                  session.data().game() == formats::GameKind::SkyNet ? "skynet"
                                                                     : "shock",
                  session.map_number());
    return label;
}

std::shared_ptr<navigation::NavMesh> DmNav::soldier_mesh(
    campaign::GameSession& session, const std::string& cache_folder) {
    const formats::MapFile* map = session.map_file();
    const retroeng::physics::CollisionWorld* level = session.static_world();
    if (map == nullptr || level == nullptr) {
        return nullptr;
    }

    const DmArena arena =
        DmArena::from(*map, session.wld(), session.map_number());
    return navigation::NavCache::get(
        name_of(session), *level,
        navigation::nav_agents::bot(),
        cells(arena, navigation::nav_agents::soldier_cells()), cache_folder);
}

std::shared_ptr<navigation::NavMesh> DmNav::jeep_mesh(
    campaign::GameSession& session, const std::string& cache_folder) {
    const formats::MapFile* map = session.map_file();
    const retroeng::physics::CollisionWorld* level = session.static_world();
    if (map == nullptr || level == nullptr) {
        return nullptr;
    }

    const DmArena arena =
        DmArena::from(*map, session.wld(), session.map_number());
    return navigation::NavCache::get(
        name_of(session) + "-jeep", *level,
        navigation::nav_agents::jeep(),
        cells(arena, navigation::nav_agents::jeep_cells()), cache_folder);
}

BotRides DmNav::rides(campaign::GameSession& session,
                       const std::vector<DmVehicle>& vehicles,
                       const std::string& cache_folder) {
    BotRides rides;
    const formats::MapFile* map = session.map_file();
    if (map == nullptr) {
        return rides;
    }

    rides.ceiling = vehicles::VehicleController::ceiling_of(*map);
    const bool jeep_parked = std::any_of(
        vehicles.begin(), vehicles.end(), [](const DmVehicle& vehicle) {
            return vehicle.kind == missions::VehicleMode::Jeep;
        });
    if (jeep_parked) {
        rides.jeep = jeep_mesh(session, cache_folder);
    }
    return rides;
}

}  // namespace skynet::net
