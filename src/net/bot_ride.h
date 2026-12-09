#pragma once

// Port of SkyNet.Game/Net/BotRide.cs: a bot's jeep or HK — the campaign's
// VehicleController on the bot's body, fed a stick and keys as a human drives
// it; the jeep's turret turned as a human's mouse turns it.
//
//   jeep: path (jeep mesh) --> pursuit point --> wheel ~ heading error
//                               +--> speed cap: turn radius, next corner, goal
//         no progress for 1 s --> back up 1 s, wheel the other way (3 in 12 s:
//         stuck_long)
//   HK:   goal --> level speed;  highest ground under and ahead + cruise -->
//         height;  blocked ahead --> climb and slow, at the ceiling sideways
//
// No clock of its own: drive() runs one tick.

#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/loop.h"
#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_mesh.h"
#include "world/navigation/nav_query.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/ramming.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::net {

using retroeng::Vec3;

/// What bots need to drive on an arena: the jeep's nav mesh (null: no jeep
/// parked, or straight at the goal) and the HK's ceiling (the map's marker 3;
/// +inf none).
struct BotRides {
    std::shared_ptr<const navigation::NavMesh> jeep;
    float ceiling = std::numeric_limits<float>::infinity();

    static BotRides none() { return BotRides{}; }
};

/// How a ride goes at its goal.
enum class RideStyle {
    /// Gets there and stops (a roam goal, a last seen place, an orbit point).
    Arrive,
    /// Full speed into it (the jeep's ram).
    Ram,
    /// Down to the ground and still (the HK before its driver climbs out).
    Land,
};

class BotRide {
public:
    /// A body the jeep's feelers keep clear of besides the level (feet and
    /// radius): the parked vehicles, the other bodies; the brain fills it every
    /// tick.
    struct Obstacle {
        Vec3 at;
        float radius = 0.0f;
    };

    // ---- jeep ----
    /// The pursuit point runs this far ahead on the path: speed x look_time
    /// within the bounds.
    static constexpr float look_min = 100.0f;
    static constexpr float look_max = 450.0f;
    static constexpr float look_time = 0.5f;
    /// A corner turning more than this (rad) slows the car and holds the
    /// pursuit point.
    static constexpr float sharp_turn = 0.35f;
    /// Wheel per radian of heading error.
    static constexpr float steer_gain = 2.5f;
    /// A corner this near is passed; the goal this near is reached.
    static constexpr float corner_reached = 150.0f;
    static constexpr float arrived = 150.0f;
    /// The goal moved this far, the car this far off its leg: a new path.
    static constexpr float repath_moved = 200.0f;
    static constexpr float off_path = 250.0f;
    static constexpr float repath_every = 1.0f;
    /// The slowest a car goes that still has to turn (the wheel bites over
    /// 21.45 u/s).
    static constexpr float crawl_speed = 90.0f;
    /// A heading error over back_err backs the car round until under drive_err
    /// (rad).
    static constexpr float back_err = 2.2f;
    static constexpr float drive_err = 1.0f;
    /// A back spell: at most back_max, a stall once past back_stall under
    /// stall_speed backwards; the next waits back_wait (s).
    static constexpr float back_max = 4.0f;
    static constexpr float back_stall = 0.5f;
    static constexpr float stall_speed = 30.0f;
    static constexpr float back_wait = 1.5f;
    /// Brakes used for the planned stops: a share of the jeep's 459, for
    /// margin.
    static constexpr float plan_brake =
        vehicles::VehicleController::jeep_brake * 0.7f;
    /// Throttle when under the cap by this, brake when over by this.
    static constexpr float speed_slack_up = 15.0f;
    static constexpr float speed_slack_down = 40.0f;
    /// The feelers: reach (speed x feel_time within the bounds), the side
    /// ones' angle (rad), how hard a blocked one swerves, how high the swept
    /// sphere rides; a face steeper than climb_normal_y's (35 degrees, the
    /// mesh's slope) blocks.
    static constexpr float feel_time = 0.6f;
    static constexpr float feel_min = 120.0f;
    static constexpr float feel_max = 400.0f;
    static constexpr float feeler_angle = 0.6f;
    static constexpr float avoid_gain = 2.0f;
    static constexpr float feel_lift = 10.0f;
    static constexpr float climb_normal_y = 0.82f;
    /// Under this progress in a check window it is stuck: back up.
    static constexpr float stuck_window = 1.0f;
    static constexpr float stuck_moved = 40.0f;
    static constexpr float reverse_for = 1.0f;
    /// This many stuck spells within the window: stuck for long (the brain
    /// gets out).
    static constexpr int stuck_long_count = 3;
    static constexpr float stuck_long_window = 12.0f;

    // ---- HK ----
    /// Height of the hull's bottom over the highest ground under and ahead.
    static constexpr float cruise = 300.0f;
    /// Ground rays start this far over the hull (a ridge ahead taller than the
    /// HK).
    static constexpr float ground_from = 900.0f;
    static constexpr float ground_reach = 6000.0f;
    /// Keeps the eye this far under the ceiling.
    static constexpr float ceiling_margin = 40.0f;
    /// Vertical speed per unit of height error, and its bounds.
    static constexpr float height_gain = 2.0f;
    static constexpr float sink_max = 350.0f;
    static constexpr float rise_max = 500.0f;
    /// The sweep ahead: this much plus a second of flight, the hull's sphere a
    /// little wider.
    static constexpr float sweep_base = 250.0f;
    static constexpr float sweep_widen = 1.1f;
    /// The pace under a ceiling too low to cruise; a touch faster than
    /// crash_speed is a crash.
    static constexpr float low_ceiling_pace = 0.5f;
    static constexpr float crash_speed = 150.0f;
    /// A climb over something ahead aims this far over the current height.
    static constexpr float climb_over = 400.0f;
    /// Climb keys go down past this share of the climb speed.
    static constexpr float key_deadband = 0.3f;
    /// A gap this small under the hull is landed.
    static constexpr float landed_gap = 30.0f;

    /// The energy pool's start (the guns of VehicleGuns' pool 10).
    static constexpr float energy_start = 1000.0f;

    /// `turret_rate`: how fast the turret (the HK's nose) swings to the aim
    /// (rad/s).
    BotRide(player::PlayerController& body,
            retroeng::physics::CollisionWorld& world,
            const weapons::WeaponTable& table, const BotRides& rides,
            float turret_rate);

    BotRide(const BotRide&) = delete;
    BotRide& operator=(const BotRide&) = delete;

    vehicles::VehicleController& controller() noexcept { return controller_; }
    const vehicles::VehicleController& controller() const noexcept {
        return controller_;
    }
    missions::VehicleMode mode() const { return controller_.mode(); }
    bool riding() const {
        return controller_.mode() != missions::VehicleMode::Foot;
    }

    /// Seconds driven, stuck spells, the jeep's bounces (off walls, rams), the
    /// HK's crashes (touches of the level).
    float seconds() const { return seconds_; }
    int stuck() const { return stuck_; }
    int bounces() const { return bounces_; }
    int crashes() const { return crashes_; }
    /// The goal of the last drive() is reached (within arrived).
    bool at_goal() const { return at_goal_; }
    /// Stuck often lately: the vehicle cannot get on.
    bool stuck_long() const;
    /// The HK's hull rests on something.
    bool landed() const;
    /// The jeep's path corners still ahead (none in the HK).
    std::vector<Vec3> path() const;

    /// What the jeep's feelers also keep clear of besides the level; the brain
    /// fills it every tick.
    std::vector<Obstacle> obstacles;

    /// The ram (the jeep's; set by the brain, its targets the other players).
    vehicles::Ramming* ram() const { return ram_; }
    void set_ram(vehicles::Ramming* ram) { ram_ = ram; }

    /// Into `mode` where the body stands, facing `yaw` (the parked vehicle's
    /// heading): a fresh seat, the guns charged.
    void enter(missions::VehicleMode mode, float yaw);

    /// The jeep's mesh is within `reach` of `at` (no mesh: anywhere).
    bool on_mesh(const Vec3& at, const Vec3& reach) const;

    /// Back on foot (the body keeps its place).
    void leave();

    /// The vehicle's gun is ready for `record` (the energy pool has its
    /// cost); spends it when so. Records off pool 10 (rockets) always.
    bool spend(const weapons::WeaponRecord& record);

    /// One tick towards `goal` (none: hold still) aiming at `aim` (none:
    /// ahead).
    void drive(float dt, const std::optional<Vec3>& goal,
               const std::optional<Vec3>& aim, RideStyle style);

private:
    /// The keys a bot driver holds: RUN (the HK's fast sidestep), climb, sink.
    static const player::PlayerActions& keys();

    // ---- jeep ----
    void jeep(float dt, const std::optional<Vec3>& goal,
              const std::optional<Vec3>& aim, RideStyle style);
    /// How far along `yaw` the hull's sphere goes before it meets something it
    /// cannot drive up, or one of the obstacles (a share of `reach`; 1: clear).
    float feel(float yaw, float reach) const;
    /// The top speed whose tightest circle is `radius`.
    static float speed_for(float radius);
    /// The stick for `cap`: throttle under it, brake well over it, else coast.
    float throttle(float cap) const;
    /// The turret (the view) swings to `aim` at the turret rate.
    void turret(float dt, const std::optional<Vec3>& aim);
    /// The pursuit point: look_min-look_max along the path to `goal`; also the
    /// distance to and the turn at the next corner, and the path left.
    Vec3 pursuit(const Vec3& goal, float dt, float& corner_dist,
                 float& corner_turn, float& left);
    /// A path to `goal` on the jeep's mesh when the goal moved, the car strayed
    /// or repath_every passed; the corners passed are skipped.
    void plan(const Vec3& goal, float dt);
    bool off_leg(const Vec3& p) const;
    /// No progress for stuck_window while it means to move: a spell of reverse.
    void progress(float dt, float err);

    // ---- HK ----
    void hk(float dt, const std::optional<Vec3>& goal,
            const std::optional<Vec3>& aim, RideStyle style);
    /// The stick and the climb keys for level speed `want` and climb `vy`.
    void mix(const Vec3& want, float vy, float& fwd, float& str,
             int& vert) const;
    /// The highest ground under `p` and at the spots ahead along `heading`.
    float ground(const Vec3& p, const Vec3& heading) const;
    /// The first surface under a point over `p`; its own height when none.
    float ground(const Vec3& p) const;
    /// The hull's sphere would hit the level within a second's flight plus
    /// sweep_base.
    bool blocked(const Vec3& p, const Vec3& want) const;
    /// The first free way off the heading, at half speed; none: hover.
    Vec3 detour(const Vec3& p, const Vec3& want) const;

    // ---- shared ----
    /// The controller's tick with the stick at (`str`, `fwd`).
    void step(float dt, float fwd, float str, std::uint64_t keys_down);

    /// VehicleGuns::tick's recharge: 300 a second, firing or not.
    void recharge(float dt);

    player::PlayerController& body_;
    retroeng::physics::CollisionWorld& world_;
    const weapons::WeaponTable& table_;
    std::unique_ptr<navigation::NavQuery> nav_;
    float ceiling_ = std::numeric_limits<float>::infinity();
    float turret_rate_ = 1.0f;
    vehicles::VehicleController controller_;
    vehicles::Ramming* ram_ = nullptr;

    // The jeep's path.
    std::vector<Vec3> corners_;
    std::vector<Vec3> points_;
    std::optional<Vec3> path_to_;
    int corner_ = 0;
    float repath_t_ = 0.0f;

    float clock_ = 0.0f;
    float check_t_ = 0.0f;
    float reverse_t_ = 0.0f;
    float reverse_wheel_ = 0.0f;
    Vec3 check_at_{};
    float str_ = 0.0f;
    bool touching_ = false;
    bool backing_ = false;
    float back_t_ = 0.0f;
    float back_wait_ = 0.0f;
    float backed_at_ = -std::numeric_limits<float>::infinity();
    std::vector<float> stuck_at_;

    float energy_ = energy_start;

    float seconds_ = 0.0f;
    int stuck_ = 0;
    int bounces_ = 0;
    int crashes_ = 0;
    bool at_goal_ = false;
};

}  // namespace skynet::net
