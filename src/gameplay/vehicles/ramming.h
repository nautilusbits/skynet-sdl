#pragma once

// Port of SkyNet.Game/Vehicles/Ramming.cs: the jeep driving into things (DOS
// v1.01 0x135a7e, run once per move from the jeep's post-move 0x135588; the
// Godot port's fly_camera.gd _ram_check). The car's position and heading are
// saved before the move; after it, the first target the hull box touches that
// it did not touch before the move gets ObjHit (0x139019) with the speed field
// >> 9 - the field is u/s * 256, so floor(v/2) at v u/s, and a reversing car
// deals nothing (ObjHit clamps a negative hit to 0). No difficulty factor
// (that lives in the projectile impact path, not in ObjHit), and the ram does
// the driver and the hull no harm (what hurts him is the robot's death blast
// as he rolls over the wreck). ObjHit's carry decides:
//  - destroyed: the car drives on at 7/8 speed, sound 30;
//  - survived, or nothing with hit points: the saved state comes back and the
//    speed is NEGATED (0x1355c5), the wheel centred (0x1355d1), sound 30 - the
//    car bounces off.
//
// Targets are the level's DamageTargets: robots as their spheres, breakable
// records (the MAP.260 car-wash door CWDOOR, 60 points: one ram above
// 120 u/s) through the collision triangles they own. The port's addition
// (Godot RAM_REARM): one target is hit at most once per 0.3 s; inside that
// wait the car is only stopped - without it, holding the throttle against a
// robot re-hits it every few ticks at one tick's worth of speed.

#include <functional>
#include <unordered_map>
#include <vector>

#include "gameplay/weapons/damage.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::vehicles {

/// What one ram did to the car (Ramming::check).
enum class RamOutcome {
    /// Nothing new touched: the move stands.
    None,
    /// The target broke: the car drives on at 7/8 of its speed.
    DroveThrough,
    /// The target held: the move is undone, the speed negated, the wheel
    /// centred.
    Bounced,
    /// The same target again within Ramming::rearm: the move is undone, the
    /// car stops, no hit.
    Stopped,
};

/// One ram: the target, the points it took, the car's speed and the outcome.
struct RamEvent {
    Damageable* target = nullptr;
    float points = 0.0f;
    float speed = 0.0f;
    RamOutcome outcome = RamOutcome::None;
};

class Ramming {
public:
    /// Below this speed (u/s, either way) there is no ram.
    static constexpr float min_speed = 2.0f;
    /// The ram box's half size: HUMMER.3D is 106 x 75 x 227, plus a few units
    /// (x across, y up, z along).
    static constexpr retroeng::Vec3 half{57.0f, 30.0f, 118.0f};
    /// The box's centre over the hull's bottom, so a flat floor never counts
    /// as a touch.
    static constexpr float lift = 50.0f;
    /// The port's wait before one target can be rammed again (s).
    static constexpr float rearm = 0.3f;
    /// A destroyed target lets the car on at this part of its speed.
    static constexpr float drive_on_factor = 0.875f;

    Ramming(retroeng::physics::CollisionWorld& world, DamageTargets& targets);

    /// A ram happened (the app logs it).
    std::function<void(const RamEvent&)> rammed;

    /// Forgets the waits (a new map, a new ride).
    void reset();

    /// One move of the car from (`pre_pos`, `pre_yaw`) to (`pos`, `yaw`) at
    /// `speed`: deals the hit and says what the car must do. Positions are the
    /// hull's bottom.
    RamOutcome check(const retroeng::Vec3& pre_pos, float pre_yaw,
                     const retroeng::Vec3& pos, float yaw, float speed,
                     float dt);

    /// The live targets the ram box overlaps with the car at `at` facing
    /// `yaw`, in a stable order (spheres first, then records by triangle
    /// order).
    void touching(const retroeng::Vec3& at, float yaw,
                  std::vector<Damageable*>& into);

    /// The points ObjHit gets at `speed` u/s: floor(v/2), 0 backing up.
    static float damage_at(float speed);

private:
    static constexpr int prune_at = 16;

    static retroeng::Vec3 local(const retroeng::Vec3& d,
                                const retroeng::Vec3& right,
                                const retroeng::Vec3& back);
    static bool sphere_overlaps(const retroeng::Vec3& centre, float radius);
    /// Triangle against the box (Akenine-Moller's separating axes: the box's 3
    /// axes, the face normal, the 9 edge cross products), all in the box's frame.
    static bool triangle_overlaps(const retroeng::Vec3& v0,
                                  const retroeng::Vec3& v1,
                                  const retroeng::Vec3& v2);

    retroeng::physics::CollisionWorld* world_ = nullptr;
    DamageTargets* targets_ = nullptr;
    std::unordered_map<Damageable*, float> next_;
    std::vector<retroeng::physics::Triangle> tris_;
    std::vector<Damageable*> now_;
    std::vector<Damageable*> before_;
    float clock_ = 0.0f;
};

}  // namespace skynet::vehicles
