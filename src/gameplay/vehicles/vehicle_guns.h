#pragma once

// Port of SkyNet.Game/Vehicles/VehicleGuns.cs: a vehicle's two guns on the
// WeaponSystem (the Godot port's VEHICLE_WEAPONS, _throw_secondary and
// _regen_vehicle_energy):
//  - FIRE: the jeep's laser (record 24), the HK's plasma (21; 20 is the
//    other barrel); THROW: the rocket pod (25 jeep, 22/23 HK). DOS 0x1257a4
//    picks both by mode (4 jeep, 8 HK): FIRE 0x44476 = {0, 24, 21}, THROW
//    0x4449a = {15, 25, 22};
//  - the barrels take turns: DOS negates the record's muzzle x after every
//    shot in a vehicle (0x125e5e);
//  - pool 10 (vehicle energy, 1000 of 2000, 100 a bolt) recharges 300 a
//    second, firing or not (DOS 0x13202b); short of a bolt's cost the gun
//    clicks dry. Pool 11 holds the rockets.

#include <optional>
#include <vector>

#include "world/missions/vehicle_mode.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::vehicles {

class VehicleGuns : public weapons::WeaponMount {
public:
    static constexpr int energy_pool = 10;
    static constexpr int rocket_pool = 11;
    static constexpr float regen_per_second = 300.0f;

    explicit VehicleGuns(missions::VehicleMode mode) : mode_(mode) {}

    missions::VehicleMode mode() const noexcept { return mode_; }
    /// The record on FIRE: jeep laser 24, HK plasma 21.
    int gun() const { return gun_of(mode_); }
    /// The record on THROW: jeep rockets 25, HK rockets 22.
    int pod() const { return pod_of(mode_); }

    static int gun_of(missions::VehicleMode mode);
    static int pod_of(missions::VehicleMode mode);
    /// The records a vehicle mounts.
    static std::vector<int> records(missions::VehicleMode mode);

    void tick(weapons::Inventory& inventory, float dt) override;
    std::optional<Triggered> trigger(bool secondary,
                                     weapons::Inventory& inventory) override;
    void fired(bool secondary, weapons::FireResult result) override;
    /// The jeep's muzzle takes no lead (fly_camera.gd _muzzle_point: the car
    /// keeps its speed elsewhere); the HK's does.
    weapons::Shooter aim(const weapons::Shooter& shooter) override;

private:
    missions::VehicleMode mode_ = missions::VehicleMode::Foot;
    bool gun_mirror_ = false;
    bool pod_mirror_ = false;
    float regen_carry_ = 0.0f;
};

}  // namespace skynet::vehicles
