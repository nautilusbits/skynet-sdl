// Port of SkyNet.Game/Net/DmAvatar.cs.

#include "net/dm_avatar.h"

#include <algorithm>
#include <utility>

namespace skynet::net {

namespace {

constexpr float tau = 6.283185307179586476925286766559f;

}  // namespace

DmAvatar::DmAvatar(int id_, std::string name_, DmClass cls_)
    : id(id_), name(std::move(name_)), cls(cls_) {}

void DmAvatar::apply_pose(Vec3 pos, float yaw_, float pitch_, int flags_,
                          float car_yaw_) {
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) ||
        !std::isfinite(pos.z) || !std::isfinite(yaw_) ||
        !std::isfinite(pitch_)) {
        return;
    }

    if (!std::isfinite(car_yaw_)) {
        car_yaw_ = yaw_;
    }

    // Into or out of a vehicle: the heading is the car's from the first pose,
    // no swing.
    const bool boarded = DmProtocol::vehicle_of(flags_) != vehicle();
    target_ = pos;
    target_yaw_ = yaw_;
    target_pitch_ = pitch_;
    target_car_yaw_ = car_yaw_;
    flags = flags_;
    if (!has_target_) {
        has_target_ = true;
        position = pos;
        yaw = yaw_;
        pitch = pitch_;
        car_yaw = car_yaw_;
    }

    if (boarded) {
        car_yaw = car_yaw_;
    }

    if ((flags & DmProtocol::flag_firing) != 0 && is_alive) {
        play(attack, clip != attack);
    }
}

void DmAvatar::fired() {
    if (is_alive) {
        play(attack, true);
    }
}

void DmAvatar::spawn_at(Vec3 feet, float yaw_) {
    is_alive = true;
    dead_for = 0.0f;
    has_target_ = true;
    position = feet;
    target_ = feet;
    yaw = yaw_;
    target_yaw_ = yaw_;
    flags = 0;
    moving_ = 0.0f;
    car_yaw = yaw_;
    target_car_yaw_ = yaw_;
    play(idle, true);
}

void DmAvatar::set_alive(bool alive_, Vec3 feet, float yaw_) {
    if (alive_) {
        spawn_at(feet, yaw_);
    } else {
        is_alive = false;
        dead_for = hide_after_death;
    }
}

bool DmAvatar::die() {
    if (!is_alive) {
        return false;
    }

    is_alive = false;
    dead_for = 0.0f;
    play(death, true);
    return true;
}

void DmAvatar::step(float dt) {
    if (!is_alive) {
        dead_for += dt;
        step_clip(dt);
        return;
    }

    if (has_target_) {
        const float k = std::clamp(dt * lerp_rate, 0.0f, 1.0f);
        const Vec3 before = position;
        position = retroeng::lerp(position, target_, k);
        if (retroeng::distance(position, target_) > snap_distance) {
            position = target_;
        }

        yaw = lerp_angle(yaw, target_yaw_, k);
        car_yaw = lerp_angle(car_yaw, target_car_yaw_, k);
        pitch += (target_pitch_ - pitch) * k;
        moving_ = (flags & DmProtocol::flag_moving) != 0 ||
                          retroeng::distance(position, before) > 0.5f
                      ? moving_hold
                      : std::max(moving_ - dt, 0.0f);
    }

    if (clip != attack && clip != death) {
        play(moving_ > 0.0f ? walk : idle);
    }

    step_clip(dt);
}

void DmAvatar::take_damage(const Damage& damage) {
    if (is_alive && damage.points > 0.0f) {
        if (hit) {
            hit(*this, damage.points);
        }
    }
}

void DmAvatar::play(const AvatarClip& next, bool restart) {
    if (clip == next && !restart) {
        return;
    }

    clip = next;
    clip_frame = 0;
    clip_time_ = 0.0f;
}

void DmAvatar::step_clip(float dt) {
    if (clip.frames() <= 1) {
        return;
    }

    clip_time_ += dt;
    const float frame_time = 1.0f / (clip.fps > 0.0f ? clip.fps : 10.0f);
    while (clip_time_ >= frame_time) {
        clip_time_ -= frame_time;
        if (++clip_frame < clip.frames()) {
            continue;
        }

        if (clip == attack) {
            play(idle);
            return;
        }

        // The death holds its last frame; the rest loop.
        clip_frame = clip == death ? clip.frames() - 1 : 0;
    }
}

int DmAvatar::t800_frame() const {
    const AvatarClip& chosen =
        clip == death       ? t800_clips[3]
        : clip == attack    ? t800_clips[2]
        : (clip == walk || clip == run) ? t800_clips[1]
                                        : t800_clips[0];
    return chosen.first +
           (chosen.frames() <= 1
                ? 0
                : std::min(clip_frame * chosen.frames() /
                               std::max(clip.frames(), 1),
                           chosen.frames() - 1));
}

float DmAvatar::lerp_angle(float from, float to, float k) {
    float d = std::fmod(to - from, tau);
    if (d > tau / 2.0f) {
        d -= tau;
    } else if (d < -tau / 2.0f) {
        d += tau;
    }

    return from + d * k;
}

}  // namespace skynet::net
