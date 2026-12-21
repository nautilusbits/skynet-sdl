#pragma once

// Port of SkyNet.Game/Player/PlayerController.cs and PlayerController.Water.cs:
// the soldier on foot, one fixed tick at a time, with the Godot port's rules
// and DOS's numbers (docs/game-logic/player-movement.md; the Godot port's
// fly_camera.gd _walk/_step_up/_crouch/_fly):
//  - the keys pull the horizontal speed towards walk 250 / run 400 forward,
//    250 back, strafe 210 / 310, at 1500 u/s^2 both ways; diagonals are not
//    normalised;
//  - gravity 392 u/s^2, a 177 u/s jump only when standing on a floor with the
//    eye at its full 75; landing faster than 396 u/s costs (v - 396)*1113/256
//    points;
//  - floors are faces whose normal Y >= cos 40; steeper ones are walls to slide
//    along, never climbed; a walkable slope, terrain or mesh, is crossed at the
//    full horizontal speed (DOS re-finds the floor under the feet,
//    FUN_0012b18c); on a floor the body follows it down up to 25 units (the
//    same probe), off a higher ledge it falls; the deathmatch snaps 150;
//  - a grounded body stopped by a wall tries to step up: rise 25 (then 12),
//    advance, drop onto a walkable floor at least 2 units above the feet: DOS
//    walks onto a floor up to 25 over the feet and counts a higher one as a
//    wall (FUN_0012b18c, 0x12b6aa: cmp edi, -0x19). The deathmatch keeps the
//    port's 80 (then 48, 24, 12), which its bots' meshes are baked for;
//  - crouch drops the eye to 35 at 100 u/s, only on the ground; while the eye is not at 75 he
//    cannot move: every speed is zeroed (FUN_0012ae00), so there is no
//    crouch-walking (the body stays);
//  - noclip flies along the view at 3500 u/s (x 2.5 running) through everything.
// In water the top speeds halve and the acceleration quarters while wading;
// submerged the gravity drops to 150, the jump to 100 and the mouse look halves
// (SKYNET.EXE FUN_0012c15d, every frame from FUN_0012ae00).
//
// The body: three spheres of radius 15 stacked over 83 units. DOS's (table
// 0x38df9) are at 7, 23 and 40 under the eye, reaching 8 over it: 83 over
// the feet. Its lowest stops 20 over the feet, where the floor probe takes
// over; here the stack reaches the feet and the 25 step covers that band.
// `position` is the feet. Ceilings collide. World axes: Y up, -Z north; yaw is radians about +Y, 0 looking -Z.

#include <array>
#include <optional>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"

namespace skynet::player {

class PlayerController;

/// Whose feet: DOS's campaign soldier, or the port's deathmatch body its bots'
/// navigation meshes are baked for (a higher step and floor snap).
enum class FootRules { Dos, Arena };

/// Whether the walk bobs the view (DOS's campaign) or not (its network game).
enum class HeadBob { On, Off };

/// The game's action ids the soldier reads from a TickInput; -1: not bound.
struct PlayerActions {
    int forward = -1;
    int back = -1;
    int left = -1;
    int right = -1;
    int run = -1;
    int jump = -1;
    int crouch = -1;
    int turn_left = -1;
    int turn_right = -1;
    int look_up = -1;
    int look_down = -1;
    int slide = -1;
};

/// Something that moves the player's body in place of the soldier's legs (a
/// vehicle, SkyNet.Game.Vehicles.VehicleController): it sets the position,
/// view and eye itself.
class PlayerMover {
public:
    virtual ~PlayerMover() = default;

    virtual void step(PlayerController& body, const retroeng::TickInput& tick,
                      float seconds, const PlayerActions& actions) = 0;
};

/// The eye and the view between the last two ticks.
struct PlayerView {
    retroeng::Vec3 eye;
    float yaw = 0.0f;
    float pitch = 0.0f;
    retroeng::Mat4 view;
};

class PlayerController {
public:
    static constexpr float walk_speed = 250.0f;
    static constexpr float run_speed = 400.0f;
    static constexpr float strafe_speed = 210.0f;
    static constexpr float strafe_run_speed = 310.0f;
    static constexpr float ground_accel = 1500.0f;
    static constexpr float gravity = 392.0f;
    static constexpr float jump_speed = 177.0f;
    static constexpr float eye_height = 75.0f;
    static constexpr float crouch_eye = 35.0f;
    static constexpr float crouch_rate = 100.0f;
    static constexpr float fly_speed = 3500.0f;
    static constexpr float fly_run = 2.5f;
    static constexpr float foot_max_slope_degrees = 40.0f;
    /// DOS's step (0x12b6aa) and the deathmatch's (step_height: its bots'
    /// meshes).
    static constexpr float dos_step = 25.0f;
    static constexpr std::array<float, 2> dos_step_rises{dos_step, 12.0f};
    static constexpr float step_height = 80.0f;
    static constexpr std::array<float, 4> step_rises{step_height, 48.0f, 24.0f,
                                                     12.0f};
    /// A body in the air and not rising steps onto a walkable floor up to
    /// this far above its feet (DOS FUN_0012b18c, 0x12b6c0: the floor
    /// re-find's 25): a jump's 41 reaches a ledge 66 up.
    static constexpr float ledge_rise = 25.0f;
    static constexpr float step_probe = 14.0f;
    /// How far down a floor is followed: DOS's probe (0x12b6aa), the
    /// deathmatch's snap.
    static constexpr float dos_floor_snap = 25.0f;
    /// A slope too steep to stand on carries a crouch this close to the feet.
    static constexpr float ground_touch = 2.0f;
    static constexpr float floor_snap = 150.0f;
    static constexpr float fall_safe_speed = 396.0f;
    static constexpr float fall_points_per_unit = 1113.0f / 256.0f;
    static constexpr float key_turn_start = 0.098f;
    static constexpr float key_turn_max = 5.50f;
    static constexpr float key_turn_accel = 12.57f;
    static constexpr float key_look_rate = 3.14f;
    /// The pitch keys' ramp (FUN_0012ae00): from 0x20 of 2048 a second,
    /// gaining 0x800 a second, at most 0x400 (180 degrees a second).
    static constexpr float key_look_start = 0x20 * 3.14159274f / 1024.0f;
    static constexpr float key_look_accel = 0x800 * 3.14159274f / 1024.0f;
    static constexpr float key_look_max = 0x400 * 3.14159274f / 1024.0f;
    static constexpr float pitch_max = 1.178f;
    /// Mouse look, radians per unit of TickInput::look_x: DOS's ~0.176 deg per
    /// pixel.
    static constexpr float mouse_radians = 0.176f * 3.14159274f / 180.0f;
    static constexpr float body_radius = 15.0f;
    static constexpr float body_height = 83.0f;
    /// The body that passes a slab's edge over a stair, and the overlap that
    /// tells the two apart.
    static constexpr float stair_body_height = 62.0f;
    static constexpr float low_slack = 0.5f;
    static constexpr float stair_min_rise = 2.0f;
    /// How far clear of a surface a move stops.
    static constexpr float skin = 0.25f;
    /// Anti-wedge (fly_camera.gd _track_stuck): this long pushing without
    /// progress tries a lift or a push out; this long returns to the last free
    /// spot.
    static constexpr float stuck_time = 0.35f;
    static constexpr float stuck_reset_time = 1.8f;

    /// cos(40 deg).
    static const float floor_min_y;

    /// Water (PlayerController.Water.cs).
    static constexpr float wade_speed_scale = 0.5f;
    static constexpr float wade_accel = 375.0f;
    static constexpr float wade_feet_depth = 5.0f;
    static constexpr float submerged_gravity = 150.0f;
    static constexpr float submerged_jump = 100.0f;
    static constexpr float submerged_look_scale = 0.5f;

    PlayerController(retroeng::physics::CollisionWorld& world,
                     const retroeng::physics::SphereBody* body = nullptr);

    const retroeng::physics::SphereBody& body() const noexcept { return body_; }
    /// The same body, to hand to a query that takes it by reference
    /// (BodyBlock::separate).
    retroeng::physics::SphereBody& body() noexcept { return body_; }

    /// The feet.
    retroeng::Vec3 position;
    retroeng::Vec3 velocity;
    /// Radians about +Y, 0 looking -Z; not wrapped (so it interpolates).
    float yaw = 0.0f;
    /// Radians, up positive, within +/- pitch_max.
    float pitch = 0.0f;
    /// The eye above the feet: 75, down to 35 crouched (a vehicle's seat sets
    /// its own).
    float eye = eye_height;

    bool on_floor() const noexcept { return on_floor_; }
    bool on_wall() const noexcept { return on_wall_; }
    bool on_ceiling() const noexcept { return on_ceiling_; }
    const retroeng::Vec3& floor_normal() const noexcept { return floor_normal_; }
    /// The map record the feet stand on (its file offset), -1 for the ground or
    /// none.
    int floor_owner() const noexcept { return floor_owner_; }
    /// The map record of the last wall the move slid along (file offset), -1
    /// for none or the ground.
    int wall_owner() const noexcept { return wall_owner_; }
    /// How many slide steps of the last move stopped on `owner`'s faces.
    int hits(int owner) const;
    /// The owner of every slide step of the last move that stopped on a face.
    const std::vector<int>& hit_owners() const noexcept { return hit_owners_; }

    bool noclip = false;
    /// The deathmatch class's pace under the host's CLASSES (BALANCED's
    /// TERMINATOR 0.9, else 1); 1 in the campaign.
    float class_speed = 1.0f;
    /// A vehicle driving the body instead of the legs; null on foot. Noclip
    /// still flies.
    PlayerMover* mover = nullptr;
    /// Fall damage taken so far, in DOS's 1000-point scale (the game drains
    /// it).
    float fall_damage = 0.0f;
    /// How fast the body was falling when it landed this tick (u/s, 0: no
    /// landing this tick). Sound only (DOS's landing sound, FUN_0012b18c); not
    /// part of the simulation's state.
    float landed_speed() const noexcept { return landed_speed_; }

    /// DOS's feet in the campaign, the arena's in a deathmatch.
    FootRules foot = FootRules::Dos;
    /// The walk's bob of the view and the shot origin (FUN_0012b18c ->
    /// 0x4d104): on in the campaign, off in a network game.
    HeadBob head_bob = HeadBob::On;
    /// The bob now (units, up positive): added to the drawn eye
    /// (0x117af7) and the shots' origin (0x126296), not the body.
    float bob() const noexcept { return bob_; }

    /// The map's water surface (world Y); null on a dry map.
    std::optional<float> water_surface;

    /// The surface at least wade_feet_depth above the feet.
    bool wading() const;
    /// The surface at or above the eye (the breath runs, the palette turns).
    bool submerged() const;

    retroeng::Vec3 eye_position() const;

    /// Puts the soldier at `feet`, standing still, looking level.
    void spawn(const retroeng::Vec3& feet, float yaw);
    /// Puts the view at `feet` looking along yaw and pitch with the eye at
    /// `eye`, with no glide from where it was (a network demo's camera).
    void place(const retroeng::Vec3& feet, float yaw, float pitch, float eye);

    /// One tick of `seconds`.
    void step(const retroeng::TickInput& tick, float seconds,
              const PlayerActions& actions);

    /// A blast's shove (0x124b0c): added to the speed; the sideways part lasts
    /// until he next stands on a floor (0x12bb52), an upward one lifts him off
    /// it.
    void push(const retroeng::Vec3& speed);

    /// A mover's contact report: the floor under the body (its record, -1 the
    /// ground).
    void set_contact(bool on_floor, int floor_owner = -1,
                     std::optional<retroeng::Vec3> floor_normal = std::nullopt);

    /// The eye (bob included) and the view between the last two ticks; the
    /// mouse
    /// late-latched (#51): the last tick's turn whole and `look`, the motion
    /// the next tick takes, on top.
    PlayerView view(float alpha, retroeng::Vec2 look = {}) const;

    /// The unit view direction for a yaw and pitch.
    static retroeng::Vec3 direction(float yaw, float pitch);

private:
    static constexpr int slide_iterations = 4;
    /// The bob (FUN_0012b18c): a phase of 2048 a stride gains the forward
    /// speed x 10 a second while the vertical speed is within 5 (0x500 in
    /// 8.8); the eye moves sin(phase) x 6.
    static constexpr float bob_stride = 2048.0f;
    static constexpr float bob_per_unit = 10.0f;
    static constexpr float bob_height = 6.0f;
    static constexpr float bob_still = 5.0f;

    /// One tick of the bob from the speed the legs give.
    void step_bob(float dt, float forward_speed, float vertical_speed);

    static bool held(const retroeng::TickInput& tick, int action);
    static float move_toward(float from, float to, float by);

    void snapshot();
    void walk(float dt, float fwd, float str, bool run, bool jump_held);
    /// The feet on a floor or on a slope too steep for one.
    bool on_ground() const;
    /// A walk from `before` a slab's edge over a stair stopped, made again.
    void pass_stair_edge(const retroeng::Vec3& horizontal,
                         const retroeng::Vec3& before, float dt);
    /// A floor a step higher or lower along `way`.
    bool stair_ahead(const retroeng::Vec3& feet,
                     const retroeng::Vec3& way) const;
    void track_stuck(float dt, bool wants_move, float moved);
    void move_and_slide(float dt, bool on_floor_before);
    void step_up(const retroeng::Vec3& horizontal, float advance);
    void grab_ledge(const retroeng::Vec3& fwd);
    bool step_up_from(const retroeng::Vec3& start, const retroeng::Vec3& fwd,
                      float height);
    /// How far the body gets along `motion` (units, short of a hit by the
    /// skin).
    float travel(const retroeng::Vec3& from, const retroeng::Vec3& motion,
                 retroeng::physics::Hit& hit);
    void fly(float dt, float fwd, float str, float vert, bool run);

    // Water scales (PlayerController.Water.cs).
    float speed_scale() const;
    float accel_now() const;
    float gravity_now() const;
    float jump_now() const;
    float look_scale() const;

    retroeng::physics::CollisionWorld* world_ = nullptr;
    retroeng::physics::SphereBody body_;
    retroeng::physics::SphereBody stair_body_;
    retroeng::Vec3 previous_;
    float previous_eye_ = eye_height;
    float bob_phase_ = 0.0f;
    float bob_ = 0.0f;
    float previous_bob_ = 0.0f;
    float previous_yaw_ = 0.0f;
    float previous_pitch_ = 0.0f;
    // The last tick's mouse turn (drawn whole, not interpolated: #51);
    // presentation only.
    float mouse_yaw_ = 0.0f;
    float mouse_pitch_ = 0.0f;
    float turn_ramp_ = 0.0f;
    float look_ramp_ = 0.0f;
    float stuck_time_ = 0.0f;
    float good_time_ = 0.0f;
    std::optional<retroeng::Vec3> last_good_;
    retroeng::Vec3 contact_normals_;

    bool on_floor_ = false;
    bool on_wall_ = false;
    bool on_ceiling_ = false;
    retroeng::Vec3 floor_normal_ = retroeng::Vec3::unit_y();
    int floor_owner_ = -1;
    int wall_owner_ = -1;
    /// What the last move ran into, by collision owner: one entry per slide
    /// step stopped.
    std::vector<int> hit_owners_;
    float landed_speed_ = 0.0f;
    /// A blast's sideways shove, apart from the legs' speed.
    retroeng::Vec3 shove_;
};

}  // namespace skynet::player
