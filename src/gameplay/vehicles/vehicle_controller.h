#pragma once

// Port of SkyNet.Game/Vehicles/VehicleController.cs: the jeep and the HK as the
// player's body (docs/game-logic/vehicles.md; the Godot port's fly_camera.gd
// set_vehicle, _drive, _hover, _hk_ceiling_clamp), one fixed tick at a time
// through PlayerController::mover. The PlayerController keeps the position (the
// bottom of the hull), the eye and the VIEW: its yaw and pitch are where the
// camera - and so the guns, the use ray and the compass - point.
//
// Jeep (DOS v1.01 pedals 0x1356ec, move 0x135c95, data ds:0x23a00): four
// wheel points, no body against the ground.
//
//      FL o-----o FR     40 either side, 70 ahead and behind (0x135600)
//         |  ^  |        front pair: steering (0x23b9c)
//         | car |        rear pair: throttle and brake (0x23b98)
//      RL o-----o RR     hull: 4 spheres of 50 against meshes only
//
// Each tick: the pedals (a rear wheel down to drive or brake, a front wheel
// down to steer, either for the coasting drag); the wheel turns the heading
// (0x135a01); the wheels take their x/z from the car BEFORE it moves
// (0x135e83), the car moves by its speed in x/z (0x135dec); each wheel falls
// at 392 (0x135fb4) and, falling, lands on the highest ground at its x/z -
// the terrain at any height, a mesh top from 10 under it to 60 over it - and
// bounces back up at a third of its fall (0x135f71, reciprocal table
// 0x35c80[3]). The car stands on the higher diagonal's mean; its pitch comes
// from that side's front-rear pair, its roll from the front pair; the slope
// adds 1148*sin(pitch) while a wheel is down (0x136045). A hull touching a
// mesh undoes the tick, negates the speed and centres the wheel (0x13627e,
// 0x135db4). Port guard: DOS's test (0x144d94) is a plain overlap after the
// move and its undo puts the wheels back too, so a car whose every move -
// even the wheels' settling - touches a mesh froze for good (a robot or
// door moved into the hull, a nose tilted under an overhang). A mesh within
// 10 of the hull when the tick starts is judged on the car's x/z travel
// alone: the hull as it was, shifted; only a shift deeper into it blocks.
// Any other touch blocks as in DOS. Robots are meshes to the wheels too
// (records in DOS), never the terrain. The eye is 70 over the car
// (0x1361e1). The pedals: throttle
// 1148 / gear up to 683.6, brake 459 to -140, drag 153; the heading turns
// above 21.45 u/s at wheel*721.6 / v rad/s, at most 1.074; the wheel goes
// lock to lock in 0.305 s. The turret's pitch is +-45 degrees (0x135b04),
// its yaw about the car free. Port tuning kept: TURN keys swing the car at
// 2.4 rad/s; ENHANCED softens the view's tilt (JeepTilt::Softened).
//
// HK (mover 0x131600): thrust along the view, no gravity; 800 ahead, 400 back
// at 900 u/s^2, sidestep 400 (550 with RUN) and climb 200 at 700 u/s^2;
// pitch +-45 degrees. The mouse and keys set a target turn rate (keys 90
// degrees/s); the rate slews at 270 degrees/s^2 and stays within 90
// degrees/s, so the HK turns heavily. The ceiling is the
// first marker of type 3's Y ([0x390df]): the EYE never ends above it, and a
// move a hill would carry over it is undone with the speed back at -1/4. DOS
// has no floor band: under the ceiling the HK flies as low as the ground lets
// it. On a level start the eye rises 400 (entry 0x131fea).

#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/ramming.h"
#include "world/missions/vehicle_mode.h"
#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"

namespace skynet::formats {
class MapFile;
}

namespace skynet::vehicles {

/// How the jeep's view tilts with its wheels: DOS's whole angle at once
/// (ORIGINAL), or the port's softened, eased one (ENHANCED: 85 % of the
/// pitch, 70 % of the roll).
enum class JeepTilt { Dos, Softened };

/// The eye and the view between the last two ticks, the cab's roll included.
struct VehicleView {
    retroeng::Vec3 eye;
    retroeng::Vec3 forward;
    retroeng::Vec3 up;
    retroeng::Mat4 view;
};

class VehicleController : public player::PlayerMover {
public:
    // --- seats and bodies (fly_camera.gd VEH_EYE, VEH_CAPSULE) ---
    /// DOS 0x1361e1: the eye 0x46 over the car (the wheels' level).
    static constexpr float jeep_eye = 70.0f;
    static constexpr float hk_eye = 110.0f;
    /// The jeep's hazard probe: the Godot capsule (55 x 110) as one sphere
    /// resting on the position. The HK's world body: one sphere of 80 at the
    /// eye (body table 0x38e71).
    static constexpr float jeep_radius = 55.0f;
    static constexpr float hk_radius = 80.0f;

    // --- jeep wheels (0x135600, 0x135f71) ---
    /// Half the track and half the wheelbase ([0x23a88], [0x23a8c]).
    static constexpr float jeep_track = 40.0f;
    static constexpr float jeep_base = 70.0f;
    /// The probe 0x138d00 finds a mesh top this far over a wheel (ecx -0x3c)
    /// and this far under it (esi 0xa).
    static constexpr float jeep_step = 60.0f;
    static constexpr float jeep_probe_under = 10.0f;
    /// A landing wheel goes back up at this part of its fall (0x35c80[3]).
    static constexpr float jeep_wheel_bounce = 1.0f / 3.0f;
    /// The hull (table 0x38e2d): spheres of 50, 20 right of the centre and
    /// 55 up, at these distances ahead.
    static constexpr float jeep_hull_radius = 50.0f;
    static constexpr float jeep_hull_right = 20.0f;
    static constexpr float jeep_hull_up = 55.0f;
    static constexpr std::array<float, 4> jeep_hull_ahead = {90.0f, 24.0f,
                                                             -23.0f, -85.0f};

    // --- jeep (0x134eec) ---
    static constexpr float jeep_max_speed = 683.6f;
    static constexpr float jeep_reverse_speed = 140.0f;
    static constexpr float jeep_accel = 1148.0f;
    static constexpr float jeep_gear = 21.45f;
    static constexpr float jeep_brake = 459.0f;
    static constexpr float jeep_drag = 153.0f;
    static constexpr float jeep_turn_k = 721.6f;
    static constexpr float jeep_turn_max = 1.074f;
    static constexpr float jeep_wheel_rate = 3.28f;
    static constexpr float jeep_skid_speed = 171.0f;
    /// DOS 0x135fb4: 0x188 u/s^2 on every wheel, the soldier's gravity.
    static constexpr float jeep_gravity = 392.0f;
    static constexpr float jeep_key_turn_rate = 2.4f;
    /// ENHANCED's tilt: eased in at this rate, this part of the angle.
    static constexpr float jeep_tilt_rate = 6.0f;
    static constexpr float jeep_soft_pitch = 0.85f;
    static constexpr float jeep_soft_roll = 0.7f;
    /// The turret's pitch +-45 degrees (DOS 0x135b04); its yaw about the car is
    /// free (no clamp in DOS).
    static constexpr float jeep_aim_pitch = 3.14159274f / 4.0f;
    /// The pedals' pitch of the view (DOS 0x23aa8 >> 8, in 2048ths of a
    /// turn): the throttle lifts the nose by the speed it adds, the brake
    /// dips it by half the speed it takes, at most this much (0x135744,
    /// 0x135866).
    static constexpr float jeep_dip_max = 32.0f;
    /// Under throttle the nose settles by this much a second (0x1297b,
    /// 0x13578d).
    static constexpr float jeep_dip_settle = 297.48f;
    /// Off the pedals it settles by this much a DOS frame (0x800, 0x135969).
    static constexpr float jeep_dip_coast = 8.0f;
    /// The wheel's lean of the view: -wheel * speed * this, in 2048ths
    /// (0x135a7e: (wheel*0x4600 * speed*256) >> 26).
    static constexpr float jeep_lean = 0x4600 * 256.0f / (1 << 26);
    /// The engine loop's rate in 128ths of the clip's: idle plus the speed's
    /// revs (0x126abb: 70 + |v*256|*100 >> 16; the clip's 11025 Hz is 128).
    static constexpr float jeep_engine_idle = 70.0f;
    static constexpr float jeep_engine_revs = 100.0f / 256.0f;
    /// With no wheel down the engine revs as at 5/4 of the speed (0x135da7).
    static constexpr float jeep_engine_free = 1.25f;

    // --- HK (0x131600) ---
    static constexpr float hk_speed = 800.0f;
    static constexpr float hk_back_speed = 400.0f;
    static constexpr float hk_accel = 900.0f;
    static constexpr float hk_strafe = 400.0f;
    static constexpr float hk_strafe_run = 550.0f;
    static constexpr float hk_strafe_accel = 700.0f;
    static constexpr float hk_climb = 200.0f;
    static constexpr float hk_climb_accel = 700.0f;
    static constexpr float hk_turn_rate = 1.571f;
    /// 0x131600: the turn rates slew at 0x60000 a second (2048ths << 8), at
    /// most 0x20000 (hk_turn_rate); a mouse move of one pixel in a DOS frame
    /// asks for 0x1000 (16 2048ths a second).
    static constexpr float hk_rate_slew = 0x600 * 3.14159274f / 1024.0f;
    static constexpr float hk_mouse_rate = 16.0f;
    /// The most ticks one mouse move spreads over: 15 pictures a second.
    static constexpr int hk_mouse_ticks = 4;
    /// The HK's bank (0x131600 end): toward a quarter of the yaw rate, none
    /// under 0x1000 (in 2048ths << 8), slewing at 0xc000 a second; the
    /// camera rolls by it (0x1049b0): 22.5 degrees at the full rate.
    static constexpr float hk_bank_share = 0.25f;
    static constexpr float hk_bank_min = 0x10 * 3.14159274f / 1024.0f;
    static constexpr float hk_bank_slew = 0xc0 * 3.14159274f / 1024.0f;
    static constexpr float hk_pitch_max = 0.785f;
    /// On a level start the HK's eye rises this much over the marker (0x131fea).
    static constexpr float hk_entry_rise = 400.0f;

    // --- sounds (DOS sound ids, the Godot port's) ---
    static constexpr int sound_crash = 30;
    static constexpr int sound_skid = 29;
    static constexpr int sound_car_start = 123;

    /// The engine loops: careng1 (69) for the jeep, hk2 (48) for the HK.
    static int engine_sound(missions::VehicleMode mode);

    VehicleController(retroeng::physics::CollisionWorld& world,
                      player::PlayerController& body);

    player::PlayerController& body() noexcept { return body_; }
    const player::PlayerController& body() const noexcept { return body_; }

    missions::VehicleMode mode() const noexcept { return mode_; }
    /// The jeep's heading (radians about +Y, 0 looking -Z); the HK's is the
    /// view's.
    float car_yaw = 0.0f;
    /// The turret relative to the car (jeep).
    float aim_yaw = 0.0f;
    float aim_pitch = 0.0f;
    /// The jeep's signed forward speed (u/s).
    float speed = 0.0f;
    /// The steering wheel, -1..1 (positive: right).
    float wheel() const noexcept { return wheel_; }
    float tilt_pitch() const noexcept { return tilt_pitch_; }
    float tilt_roll() const noexcept { return tilt_roll_; }
    /// The view's roll (the cab's tilt; the HK's bank into its turn).
    float roll() const noexcept { return roll_; }
    /// The engine loop's rate, a multiple of the clip's own (1 in the HK).
    float engine_pitch() const noexcept { return engine_pitch_; }
    bool on_floor() const noexcept { return on_floor_; }
    bool on_wall() const noexcept { return on_wall_; }
    /// The jeep's wheels down after the last tick: front pair, rear pair.
    int front_down() const noexcept { return front_down_; }
    int rear_down() const noexcept { return rear_down_; }
    /// The view's tilt (the app sets it from the look).
    JeepTilt tilt = JeepTilt::Dos;
    /// The world Y the HK's eye may not rise above; +inf none.
    float ceiling = std::numeric_limits<float>::infinity();
    /// A sound to play (DOS ids: crash 30, skid 29, car start 123).
    std::function<void(int)> sound;
    /// The jeep's ram test; null: the car rams nothing. The HK has none: DOS
    /// runs 0x135a7e only from the jeep's mover, and so does the Godot port.
    Ramming* ram = nullptr;

    const retroeng::physics::SphereBody& sphere() const noexcept {
        return sphere_;
    }

    /// The marker-3 ceiling of a map (its stored Y, entity Y + 0x10), +inf
    /// when it has none.
    static float ceiling_of(const formats::MapFile& map);

    /// Climbs into `mode` (or out, for VehicleMode::Foot) where the body
    /// stands, facing its yaw: a fresh seat, stopped, the turret on the
    /// bonnet. `entry_rise`: a level start puts the HK's eye 400 over the
    /// marker.
    void enter(missions::VehicleMode mode, bool entry_rise = false);

    /// Puts a saved ride's motion back after enter (a load): the heading, the
    /// turret and the speed, with nothing to interpolate from.
    void resume(float car_yaw, float aim_yaw, float aim_pitch, float speed);

    void step(player::PlayerController& body, const retroeng::TickInput& tick,
              float seconds, const player::PlayerActions& actions) override;

    /// Runs `ram` on the move just made and applies its outcome: Bounced and
    /// Stopped undo the move.
    RamOutcome ram_after_move(const retroeng::Vec3& pre_pos, float pre_yaw,
                              float dt);

    /// The eye and the view between the last two ticks, the cab's roll
    /// included; `look`: the mouse motion the next tick takes, drawn now
    /// (late-latched, #51).
    VehicleView view(float alpha, retroeng::Vec2 look = {}) const;

    /// Where the cockpit model is drawn (HUD table 0x44700 {handle, x, y, z}:
    /// FUN_00133d26 adds (x, y, z) << 8 to every vertex, FUN_0012645c draws
    /// it at the camera). DOS y down, z ahead: the jeep's (26, 22, 8) is
    /// (26, -22, -8) here - the eye in the LEFT seat - on a pivot at the eye
    /// that rides the CAR and tilts with the cab, so the turret camera swings
    /// across it; the HK's (0, 4, 16) is (0, -4, -16), riding the camera.
    retroeng::Mat4 cockpit_world(float alpha, retroeng::Vec2 look = {}) const;

    /// The cockpit's .3D (HUD table 0x44700): HUMMER.3D, HKCOCKPT.3D.
    static const char* cockpit_model(missions::VehicleMode mode);

    /// The HUD table's (x, y, z) in Y-up axes (DOS y down, z ahead).
    static retroeng::Vec3 cockpit_offset(missions::VehicleMode mode);

private:
    static constexpr float skin = 0.25f;
    static constexpr int slide_iterations = 4;
    static constexpr int wheel_count = 4;
    /// How far over a wheel the probe looks for the terrain (DOS takes it at
    /// any height).
    static constexpr float jeep_terrain_reach = 4000.0f;
    /// A body moved further than this between ticks was put there (a load, a
    /// level start): the wheels are seated again.
    static constexpr float jeep_teleport = 200.0f;
    /// The terrain's collision owner (LevelCollision); robots are -2, map
    /// records their offset.
    static constexpr int terrain_owner = -1;
    /// A mesh this near the hull when a tick starts is judged on the car's
    /// x/z travel alone.
    static constexpr float jeep_hull_near = 10.0f;
    /// How much nearer such a mesh the shifted hull may come (float noise at
    /// the maps' coordinates).
    static constexpr float jeep_deeper_slop = 0.1f;

    /// One wheel point (DOS's 0x1c-byte record): where it is, its fall speed
    /// (u/s, up positive).
    struct Wheel {
        retroeng::Vec3 at;
        float vy = 0.0f;
    };

    /// The car's frame from its wheels (0x136045).
    struct Pose {
        float pitch = 0.0f;
        float roll = 0.0f;
        retroeng::Vec3 right{1.0f, 0.0f, 0.0f};
        retroeng::Vec3 up{0.0f, 1.0f, 0.0f};
        retroeng::Vec3 ahead{0.0f, 0.0f, -1.0f};
    };

    /// The ground a wheel stands on: its height and owner.
    struct Ground {
        float y = 0.0f;
        int owner = -1;
    };
    /// A DOS angle unit (2048 to the turn) in radians.
    static constexpr float dos_angle = 3.14159274f / 1024.0f;
    /// A DOS sound pitch of the clip's own rate (11025 Hz).
    static constexpr float dos_pitch_unit = 128.0f;
    /// DOS's game clock (Robots.DosFps).
    static constexpr float dos_fps = 35.0f;

    static bool held(const retroeng::TickInput& tick, int action);
    static float move_toward(float from, float to, float by);

    void drive(float dt, float fwd_in, float str_in);
    /// DOS 0x1356ec: throttle, brake, steering keys and the drag.
    void pedals(float dt, float fwd_in, float str_in);
    /// DOS 0x135a01: the wheel back to centre, the lean, the heading.
    void steer(float dt);
    /// DOS 0x135e83: the wheels' x/z about the car.
    void place_wheels();
    /// DOS 0x135fb4: every wheel falls.
    void fall_wheels(float dt);
    /// DOS 0x135f1e: every falling wheel lands; counts the pairs down.
    void ground_wheels();
    /// DOS 0x136045: the car's height and frame from its wheels.
    void settle_body();
    /// The wheels under the car where it stands, at rest (0x135600).
    void seat_wheels();
    /// DOS's probe 0x138d00 at a wheel; nullopt: no ground.
    std::optional<Ground> ground_at(const retroeng::Vec3& at) const;
    /// A mesh the hull touches and its nearest sphere centre's distance.
    struct HullTouch {
        int owner = 0;
        float distance = 0.0f;
    };

    /// DOS 0x13ac3e: the meshes a hull sphere, grown by `extra`, touches
    /// with the car at `at` in `pose`.
    void hull_touches(const retroeng::Vec3& at, const Pose& pose, float extra,
                      std::vector<HullTouch>& into) const;
    /// The move touched a mesh; `before`: those near the hull at `pre_pos`
    /// in `pre_pose`, judged on the travel alone.
    bool hull_blocked(const std::vector<HullTouch>& before,
                      const retroeng::Vec3& pre_pos,
                      const Pose& pre_pose) const;
    static const HullTouch* find_touch(const std::vector<HullTouch>& touches,
                                       int owner);
    /// The turret's view, the cab's tilt and the engine from the pose.
    void aim_view(float dt);
    void hover(float dt, float fwd_in, float str_in, float vert, bool run);
    /// DOS 0x131600: the mouse or keys' target rates, slewed and capped, turn
    /// the view.
    void turn_hk(float dt, float turn, float tilt, retroeng::Vec2 mouse);
    /// After the move the eye never ends above the ceiling; when the hull would
    /// then sit inside what it hit, the move is undone the DOS way (old
    /// position, speed -1/4).
    void clamp_to_ceiling(const retroeng::Vec3& was);
    /// Move, slide along what stops the HK: every contact is a wall.
    void move_and_slide(float dt);

    void snapshot();

    /// The view's yaw and pitch between the last two ticks, the mouse
    /// late-latched (#51): the last tick's turn whole and `look`, the motion
    /// the next tick takes, on top.
    retroeng::Vec2 aim(float alpha, retroeng::Vec2 look) const;

    /// What a mouse pitch of `by` turns the view now, within the jeep's aim
    /// or the HK's limit.
    float tilt_by(float by) const;

    retroeng::physics::CollisionWorld* world_ = nullptr;
    player::PlayerController& body_;
    retroeng::physics::SphereBody sphere_{jeep_radius,
                                          {retroeng::Vec3{0.0f, jeep_radius,
                                                          0.0f}}};
    missions::VehicleMode mode_ = missions::VehicleMode::Foot;
    float wheel_ = 0.0f;
    float tilt_pitch_ = 0.0f;
    float tilt_roll_ = 0.0f;
    float roll_ = 0.0f;
    bool on_floor_ = false;
    bool on_wall_ = false;
    std::array<Wheel, wheel_count> wheels_{};
    Pose pose_;
    int front_down_ = 0;
    int rear_down_ = 0;
    int floor_owner_ = -1;
    bool steered_ = false;
    retroeng::Vec3 last_pos_;
    // The pedals' pitch (DOS 0x23aa8 >> 8; negative: nose up) and the
    // wheel's lean (0x23aa0), in 2048ths.
    float dip_ = 0.0f;
    float lean_ = 0.0f;
    float engine_pitch_ = 1.0f;
    float skid_cooldown_ = 0.0f;
    retroeng::Vec3 prev_pos_;
    float prev_car_yaw_ = 0.0f;
    float prev_view_yaw_ = 0.0f;
    float prev_view_pitch_ = 0.0f;
    float prev_roll_ = 0.0f;
    float prev_tilt_pitch_ = 0.0f;
    float prev_tilt_roll_ = 0.0f;
    float prev_eye_ = 0.0f;
    float prev_dip_ = 0.0f;
    float prev_lean_ = 0.0f;
    // The last tick's mouse turn of the view (drawn whole, not
    // interpolated: #51); presentation only.
    float mouse_yaw_ = 0.0f;
    float mouse_pitch_ = 0.0f;
    // The HK's turn rates (rad/s, 0x52204 yaw, 0x52200 pitch).
    float yaw_rate_ = 0.0f;
    float pitch_rate_ = 0.0f;
    // The HK's mouse motion a tick, the ticks since it came and the ticks it
    // holds.
    retroeng::Vec2 hk_mouse_{};
    int hk_mouse_age_ = hk_mouse_ticks;
    int hk_mouse_hold_ = hk_mouse_ticks;
};

}  // namespace skynet::vehicles
