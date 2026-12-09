#pragma once

// Port of SkyNet.Game/Net/DmAvatar.cs: another player as this machine sees
// them (the Godot port's dm_avatar.gd, replicated mode): the body glides
// towards the last pose its owner sent, walks while the pose says it moves,
// plays the firing pose on a shot and the death clip on a death, then leaves
// the arena until the respawn. It is a sphere target of the local weapons:
// what they strike here is reported to the server (hit), which owns the
// health.

#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <string>

#include "retroeng/core/math.h"
#include "net/dm_avatar_table.h"
#include "net/dm_protocol.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/vehicles/vehicle_controller.h"

namespace skynet::net {

using retroeng::Vec3;

/// One clip of the avatar bodies: first and last frame, frames a second,
/// looping.
struct AvatarClip {
    int first = 1;
    int last = 1;
    float fps = 10.0f;
    bool loops = true;

    int frames() const { return last - first + 1; }
    friend bool operator==(const AvatarClip& a, const AvatarClip& b) {
        return a.first == b.first && a.last == b.last && a.fps == b.fps &&
               a.loops == b.loops;
    }
    friend bool operator!=(const AvatarClip& a, const AvatarClip& b) {
        return !(a == b);
    }
};

class DmAvatar : public Damageable {
public:
    /// The Godot port's capsule: 26 across, 88 tall; struck as a sphere about
    /// its middle.
    static constexpr float height = 88.0f;
    static constexpr float hit_radius = 40.0f;

    /// How fast the body closes on the reported pose (dm_avatar.gd LERP_RATE),
    /// and how far off it snaps instead (a respawn, a long lag).
    static constexpr float lerp_rate = 14.0f;
    static constexpr float snap_distance = 1500.0f;

    /// The body lies this long after a death, then leaves the arena.
    static constexpr float hide_after_death = 2.5f;

    /// A pose this long without movement turns the walk back to the stance.
    static constexpr float moving_hold = 0.15f;

    /// The Godot port's first body for everyone; here only when the data lacks
    /// the avatars.
    static constexpr const char* fallback_body = "T800RFL.3D";

    /// The avatar bodies' clips, measured off their vertex data
    /// (enemy_anim.gd AVATAR).
    static constexpr AvatarClip idle{1, 6, 6.0f, true};
    static constexpr AvatarClip walk{7, 14, 10.0f, true};
    static constexpr AvatarClip run{15, 24, 14.0f, true};
    static constexpr AvatarClip stagger{25, 28, 12.0f, false};
    static constexpr AvatarClip death{29, 34, 10.0f, false};
    static constexpr AvatarClip attack{35, 41, 12.0f, false};

    /// T800RFL's clips (enemy_anim.gd T800_FAMILY), for the fallback body:
    /// idle, walk, attack, death.
    static constexpr std::array<AvatarClip, 4> t800_clips{
        AvatarClip{1, 1, 10.0f, true},
        AvatarClip{6, 20, 10.0f, true},
        AvatarClip{31, 37, 5.0f, false},
        AvatarClip{46, 60, 10.0f, false}};

    DmAvatar(int id, std::string name, DmClass cls);

    int id = 0;
    std::string name;
    DmClass cls = DmClass::Human;

    /// Which of DOS's thirteen avatars the body wears (DmAvatarTable, 1..13;
    /// the server's word, one of cls).
    int avatar = 1;

    /// The feet.
    Vec3 position;

    /// Radians about +Y, 0 looking -Z (the player's convention).
    float yaw = 0.0f;
    float pitch = 0.0f;
    int flags = 0;

    /// The vehicle's heading (the jeep's turret is yaw, the view).
    float car_yaw = 0.0f;

    /// The server's word: alive between a respawn and a death.
    bool is_alive = false;

    /// Seconds since the death.
    float dead_for = 0.0f;

    AvatarClip clip = idle;

    /// The frame of the clip on show (0 = its first).
    int clip_frame = 0;

    /// Called with the points the local weapons dealt (the presenter reports
    /// it to the server).
    std::function<void(DmAvatar&, float)> hit;

    /// The vehicle they drive (the pose flags' bits 3-4, the server's word;
    /// step 9): the body is drawn as the vehicle and struck as its hull.
    missions::VehicleMode vehicle() const {
        return DmProtocol::vehicle_of(flags);
    }

    /// The server's word: alive between a respawn and a death.
    bool has_target() const { return has_target_; }

    /// Drawn: alive, or lying for hide_after_death after the death.
    bool visible() const {
        return has_target_ && (is_alive || dead_for < hide_after_death);
    }

    /// The model frame on show.
    int frame() const { return clip.first + clip_frame; }

    /// The body: DOS's avatar table (SKYNET.EXE v1.01, file offset 0x84dd0): a
    /// headless body and a head on the same frames, in the avatar's skin, as
    /// the host screen's preview shows it.
    DmAvatarLook look() const {
        return DmAvatarTable::get(DmAvatarTable::resolve(avatar, cls));
    }

    /// A vehicle as a sphere target resting on its position (the campaign's
    /// bodies: VehicleController's radii).
    static float vehicle_radius(missions::VehicleMode mode) {
        return mode == missions::VehicleMode::Hk
                   ? vehicles::VehicleController::hk_radius
                   : vehicles::VehicleController::jeep_radius;
    }

    // ---- Damageable ----
    Vec3 centre() const override {
        return position +
               Vec3{0.0f,
                    vehicle() == missions::VehicleMode::Foot
                        ? height / 2.0f
                        : vehicle_radius(vehicle()),
                    0.0f};
    }
    float radius() const override {
        if (!visible() || !is_alive) {
            return 0.0f;
        }
        return vehicle() == missions::VehicleMode::Foot
                   ? hit_radius
                   : vehicle_radius(vehicle());
    }
    bool alive() const override { return is_alive; }
    void take_damage(const Damage& damage) override;

    /// A pose from the owner (dm_avatar.gd apply_pose); the first one places
    /// the body. `car_yaw` NaN: the view's yaw.
    void apply_pose(Vec3 pos, float yaw_, float pitch_, int flags_,
                    float car_yaw_ = std::numeric_limits<float>::quiet_NaN());

    /// A shot of theirs: the firing pose.
    void fired();

    /// The server put them back in the arena (dm_avatar.gd spawn_at).
    void spawn_at(Vec3 feet, float yaw_);

    /// In the roster but not in the arena yet, or alive at `feet` (a joiner's
    /// view).
    void set_alive(bool alive_, Vec3 feet, float yaw_);

    /// The death clip, then the body goes (dm_avatar.gd die).
    bool die();

    /// One frame: the glide to the pose, the walk or stance, the clip's
    /// frames.
    void step(float dt);

    /// The model frame for the fallback T800RFL body (its own clips, same
    /// states).
    int t800_frame() const;

private:
    void play(const AvatarClip& next, bool restart = false);
    void step_clip(float dt);
    static float lerp_angle(float from, float to, float k);

    Vec3 target_;
    float target_yaw_ = 0.0f;
    float target_car_yaw_ = 0.0f;
    float target_pitch_ = 0.0f;
    bool has_target_ = false;
    float clip_time_ = 0.0f;
    float moving_ = 0.0f;
};

}  // namespace skynet::net
