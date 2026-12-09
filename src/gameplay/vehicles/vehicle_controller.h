#pragma once

// Port of SkyNet.Game/Vehicles/VehicleController.cs: the jeep and the HK as the
// player's body (docs/game-logic/vehicles.md; the Godot port's fly_camera.gd
// set_vehicle, _drive, _hover, _hk_ceiling_clamp), one fixed tick at a time
// through PlayerController::mover. The PlayerController keeps the position (the
// bottom of the hull), the eye and the VIEW: its yaw and pitch are where the
// camera - and so the guns, the use ray and the compass - point.
//
// Jeep (DOS handler 0x134eec, data ds:0x23700): the keys drive, the mouse turns
// the TURRET, which is the camera. Throttle 1148 / max(1, v / 21.45) up to
// 683.6, brake 459 to -140, coasting drag 153, the slope adds 1148*sin; the
// heading turns only on the ground above 21.45 u/s at wheel*721.6 / v rad/s, at
// most 1.074, reversed when backing; the wheel goes lock to lock in 0.305 s.
// The turret's pitch is DOS's +-0x100 of 2048 = +-45 degrees (0x135b04); its
// yaw is relative to the car (DAT_00069911) and DOS clamps it nowhere, so the
// turret turns the full circle while the cockpit stays with the car; the guns
// fire along the view. Port tuning kept: TURN keys swing the car at 2.4 rad/s,
// the cab tilts with the ground, a wall throws the car back at its own speed.
//
// HK (mover 0x131100): thrust along the view, no gravity; 800 ahead, 400 back
// at 900 u/s^2, sidestep 400 (550 with RUN) and climb 200 at 700 u/s^2;
// keyboard yaw a flat 90 degrees/s, pitch +-45 degrees. The ceiling is the
// first marker of type 3's Y ([0x390df]): the EYE never ends above it, and a
// move a hill would carry over it is undone with the speed back at -1/4. DOS
// has no floor band: under the ceiling the HK flies as low as the ground lets
// it. On a level start the eye rises 400 (entry 0x131fea).

#include <functional>
#include <limits>
#include <optional>

#include "gameplay/player/player_controller.h"
#include "world/missions/vehicle_mode.h"
#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"

namespace skynet::formats {
class MapFile;
}

namespace skynet::vehicles {

class Ramming;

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
    static constexpr float jeep_eye = 92.0f;
    static constexpr float hk_eye = 110.0f;
    /// The Godot capsules (55 x 110, 110 x 220) as one sphere each, resting on
    /// the position.
    static constexpr float jeep_radius = 55.0f;
    static constexpr float hk_radius = 110.0f;
    /// The steepest ground the wheels hold (Godot VEH_MAX_SLOPE_DEG; the
    /// soldier's is 40 degrees).
    static constexpr float jeep_max_slope_degrees = 75.0f;
    /// cos(75 degrees).
    static constexpr float jeep_floor_min_y = 0.25881905f;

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
    static constexpr float jeep_tilt_rate = 6.0f;
    /// The turret's pitch +-45 degrees (DOS 0x135b04); its yaw about the car is
    /// free (no clamp in DOS).
    static constexpr float jeep_aim_pitch = 3.14159274f / 4.0f;
    /// A wall bounce needs this speed (fly_camera.gd _drive).
    static constexpr float jeep_bounce_speed = 50.0f;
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

    // --- HK (0x131100) ---
    static constexpr float hk_speed = 800.0f;
    static constexpr float hk_back_speed = 400.0f;
    static constexpr float hk_accel = 900.0f;
    static constexpr float hk_strafe = 400.0f;
    static constexpr float hk_strafe_run = 550.0f;
    static constexpr float hk_strafe_accel = 700.0f;
    static constexpr float hk_climb = 200.0f;
    static constexpr float hk_climb_accel = 700.0f;
    static constexpr float hk_turn_rate = 1.571f;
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
    /// The view's roll (the cab's tilt; 0 in the HK).
    float roll() const noexcept { return roll_; }
    /// The engine loop's rate, a multiple of the clip's own (1 in the HK).
    float engine_pitch() const noexcept { return engine_pitch_; }
    bool on_floor() const noexcept { return on_floor_; }
    bool on_wall() const noexcept { return on_wall_; }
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

    /// Runs `ram` on the move just made and applies its outcome; true when the
    /// move was undone (the wall bounce must not negate the speed a second
    /// time).
    bool ram_after_move(const retroeng::Vec3& pre_pos, float pre_yaw, float dt);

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
    /// How far under an airborne hull the cab still tilts with the ground
    /// (DOS 0x135f7f: 0x3c).
    static constexpr float jeep_wheel_reach = 60.0f;
    /// A DOS angle unit (2048 to the turn) in radians.
    static constexpr float dos_angle = 3.14159274f / 1024.0f;
    /// A DOS sound pitch of the clip's own rate (11025 Hz).
    static constexpr float dos_pitch_unit = 128.0f;
    /// DOS's game clock (Robots.DosFps).
    static constexpr float dos_fps = 35.0f;

    static bool held(const retroeng::TickInput& tick, int action);
    static float move_toward(float from, float to, float by);

    void drive(float dt, float fwd_in, float str_in);
    void hover(float dt, float fwd_in, float str_in, float vert, bool run);
    /// After the move the eye never ends above the ceiling; when the hull would
    /// then sit inside what it hit, the move is undone the DOS way (old
    /// position, speed -1/4).
    void clamp_to_ceiling(const retroeng::Vec3& was);
    /// Move, slide along what stops the hull; `floor_min_y` nullopt: floating
    /// (every contact is a wall), else floors by the slope limit and the snap
    /// down.
    void move_and_slide(float dt, bool on_floor_before,
                        std::optional<float> floor_min_y);

    void snapshot();

    /// The floor's normal within a wheel's reach under the airborne hull
    /// (DOS wheels look 0x3c up, 0x135f7f).
    std::optional<retroeng::Vec3> ground_below() const;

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
};

}  // namespace skynet::vehicles
