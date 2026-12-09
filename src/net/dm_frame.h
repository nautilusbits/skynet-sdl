#pragma once

// A deathmatch as caught for one frame, for AvatarRenderer.

#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/vertex.h"
#include "net/dm_avatar.h"
#include "net/dm_avatar_table.h"
#include "net/dm_state.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

/// The vehicles' models in a network game (avatar table records 13 and 14, and
/// the parked ones' 0x51F04).
struct DmVehicleModels {
    static constexpr const char* parked_jeep = "NETHUMMT.3D";
    static constexpr const char* parked_hk = "NET_HKMT.3D";
    static constexpr const char* driven_jeep = "NETHUMER.3D";
    static constexpr const char* jeep_turret = "NETHMTRT.3D";
    static constexpr const char* jeep_barrel = "NETHMBRL.3D";
    static constexpr const char* driven_hk = "NET_HK.3D";
};

/// A visible avatar as caught for a frame (DmAvatar).
struct DmBody {
    missions::VehicleMode vehicle = missions::VehicleMode::Foot;
    retroeng::Vec3 position;
    float car_yaw = 0.0f;
    float yaw = 0.0f;
    DmAvatarLook look;
    int frame = 1;
    int t800_frame = 1;
    /// The gun model in hand (DmAvatarTable::gun), null none.
    const std::string* gun = nullptr;
};

/// A parked vehicle as caught for a frame (DmVehicle).
struct DmParked {
    missions::VehicleMode kind = missions::VehicleMode::Foot;
    retroeng::Vec3 position;
    float yaw = 0.0f;
};

/// A deathmatch's bodies for one frame (capture()), pooled:
/// drawn on another thread while the next tick runs (the engine-threads plan
/// B1).
class DmFrame {
public:
    std::vector<DmBody> bodies;
    std::vector<DmParked> parked;

    /// The bots' nav mesh outline and their paths (NavLines while
    /// `navmesh on`); null / empty: not shown. The outline is shared with the
    /// game, a new one per mesh: a frame keeps the one it caught.
    std::shared_ptr<const std::vector<retroeng::render::Vertex>> nav_outline;
    std::vector<retroeng::render::Vertex> nav_paths;

    /// The visible avatars' and the parked vehicles' poses.
    void capture(const std::vector<DmAvatar>& avatars,
                 const std::vector<DmVehicle>& vehicles);

    /// No bodies: no deathmatch.
    void clear();
};

}  // namespace skynet::net
