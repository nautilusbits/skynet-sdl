#pragma once

// Port of SkyNet.Game/Net/ParkedVehicleColliders.cs: the parked vehicles of a
// deathmatch as solid geometry. SKYNET.EXE v1.01 parks each one as a map
// record of its own (0x1310cc: 0x13996e makes a variant-1 mesh record, its
// model the parked NETHUMMT.3D / NET_HKMT.3D handle; 0x13110d links it into
// the cell grid at the vehicle's place and heading), so it stops bodies and
// shots as every placed mesh of the map does; boarding moves the record 10000
// away (0x130daf) and a wreck too (0x130edf). Here: the parked model's frame-0
// triangles (LevelCollision::faces) where AvatarRenderer draws it, for every
// vehicle with no driver that is not wrecked. A driven vehicle is its driver's
// avatar.
//
// (The four corners at 0x51F54 / 0x51FFE, jeep ±57 x ±72 at 45 down, HK ±50 x
// ±115 at 125 down, are the ground probes 0x126d00 / 0x126f1f set its height
// and tilt with; the HK's also bound the block under its belly.)

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"
#include "net/dm_state.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::enemies {
class EnemyModels;
}  // namespace skynet::enemies

namespace skynet::net {

class ParkedVehicleColliders : public retroeng::physics::TriangleSource {
public:
    /// The vehicles as the server has them now. The server and the client keep
    /// them in a map, so the snapshot comes by value (a few records).
    using VehiclesFn = std::function<std::vector<DmVehicle>()>;

    ParkedVehicleColliders(VehiclesFn vehicles,
                           enemies::EnemyModels& models);

    retroeng::physics::Box bounds() const override;

    void gather(const retroeng::physics::Box& box,
                std::vector<retroeng::physics::Triangle>& into) const override;

private:
    struct Shape {
        std::vector<std::array<retroeng::Vec3, 3>> faces;
        float foot_y = 0.0f;
    };

    struct Placed {
        retroeng::Vec3 at;
        float yaw = 0.0f;
        std::vector<retroeng::physics::Triangle> triangles;
        retroeng::physics::Box bounds = retroeng::physics::Box::empty();
    };

    /// The vehicle's triangles where it stands; nullopt while driven, wrecked
    /// or without a model.
    const Placed* place(const DmVehicle& v) const;

    /// The parked model's frame-0 faces (parked, else driven) and foot height.
    const Shape* shape(missions::VehicleMode kind) const;

    VehiclesFn vehicles_;
    enemies::EnemyModels& models_;
    mutable std::map<missions::VehicleMode, std::optional<Shape>> shapes_;
    mutable std::map<int, Placed> placed_;
};

}  // namespace skynet::net
