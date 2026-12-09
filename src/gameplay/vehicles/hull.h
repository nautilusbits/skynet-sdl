#pragma once

// Port of SkyNet.Game/Vehicles/Hull.cs: a vehicle's hull, the blast and shot
// target while the player rides (DOS 0x130c4a). The soldier is not hurt at
// all; the hull takes every hit 1:1 from its own pool (0x130caa: 1000 for the
// jeep, 1500 for the HK), the ARMOR bar shows it (0x13231d), and at zero the
// ride is over: the soldier dies with it (the Godot port's take_damage). No
// armour, no difficulty factor of its own (the shots' factor is
// WeaponSystem::damage_to_player, applied before the hit lands).

#include <functional>

#include "world/missions/vehicle_mode.h"
#include "gameplay/weapons/damage.h"
#include "retroeng/core/math.h"

namespace skynet::campaign {
class Soldier;
}

namespace skynet::vehicles {

class VehicleController;

class Hull : public Damageable {
public:
    static constexpr float jeep_points = 1000.0f;
    static constexpr float hk_points = 1500.0f;
    /// Where DOS measures a distance to the jeep (a death blast, 0x1359e1): 70
    /// over the wheels.
    static constexpr float jeep_centre_height = 70.0f;

    Hull(VehicleController& vehicle, campaign::Soldier* soldier);

    static float points_for(missions::VehicleMode mode);

    float points = 0.0f;
    bool god = false;

    /// A network deathmatch: the server owns the hull, so every hit it takes
    /// here (the driver's own blast, a level blast, a ram) goes to it as
    /// points, and the hull comes back in the server's answer (as
    /// Soldier::remote). Null: the campaign.
    std::function<void(float)> remote;

    /// Raised on every hit that lands (the app plays HIT2, shakes the view).
    std::function<void(float)> hurt;
    /// Raised once when the hull reaches zero.
    std::function<void()> destroyed;

    float max_points() const;
    /// 0..1 for the ARMOR bar.
    float fraction() const;

    retroeng::Vec3 centre() const override;
    float radius() const override;
    /// Where a ray first meets DOS's hull spheres within `max`: the jeep's
    /// four of 50 in the car's frame (table 0x38e2d, 0x145232), the HK's one
    /// of 80 at the eye (table 0x38e71).
    bool ray(const retroeng::Vec3& origin, const retroeng::Vec3& direction,
             float max, float& distance) const override;
    bool alive() const override;
    void take_damage(const Damage& damage) override { hit(damage.points); }

    void hit(float points);
    /// A fresh ride: the whole hull.
    void reset();

private:
    VehicleController* vehicle_ = nullptr;
    campaign::Soldier* soldier_ = nullptr;
};

}  // namespace skynet::vehicles
