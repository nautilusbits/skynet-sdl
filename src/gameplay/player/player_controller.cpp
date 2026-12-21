#include "gameplay/player/player_controller.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/view_matrix.h"
#include "world/collision/finite_push.h"

namespace skynet::player {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using retroeng::physics::SphereBody;

const float PlayerController::floor_min_y =
    std::cos(foot_max_slope_degrees * 3.14159274f / 180.0f);

PlayerController::PlayerController(CollisionWorld& world,
                                   const SphereBody* body)
    : world_(&world),
      body_(body != nullptr ? *body
                            : SphereBody::stack(body_radius, body_height, 3)),
      stair_body_(body != nullptr
                      ? *body
                      : SphereBody::stack(body_radius, stair_body_height, 3)) {}

bool PlayerController::wading() const {
    return water_surface.has_value() &&
           *water_surface - position.y >= wade_feet_depth;
}

bool PlayerController::submerged() const {
    return water_surface.has_value() && *water_surface >= eye_position().y;
}

float PlayerController::speed_scale() const {
    return wading() ? wade_speed_scale : 1.0f;
}

float PlayerController::accel_now() const {
    return wading() ? wade_accel : ground_accel;
}

float PlayerController::gravity_now() const {
    return wading() && submerged() ? submerged_gravity : gravity;
}

float PlayerController::jump_now() const {
    return wading() && submerged() ? submerged_jump : jump_speed;
}

float PlayerController::look_scale() const {
    return wading() && submerged() ? submerged_look_scale : 1.0f;
}

Vec3 PlayerController::eye_position() const {
    return position + Vec3{0.0f, eye, 0.0f};
}

void PlayerController::spawn(const Vec3& feet, float yaw) {
    position = feet;
    velocity = Vec3::zero();
    this->yaw = yaw;
    pitch = 0.0f;
    eye = eye_height;
    on_floor_ = false;
    shove_ = Vec3::zero();
    turn_ramp_ = 0.0f;
    look_ramp_ = 0.0f;
    bob_phase_ = bob_ = previous_bob_ = 0.0f;
    stuck_time_ = good_time_ = 0.0f;
    last_good_.reset();
    snapshot();
}

void PlayerController::place(const Vec3& feet, float yaw, float pitch,
                             float eye) {
    position = feet;
    velocity = Vec3::zero();
    this->yaw = yaw;
    this->pitch = std::clamp(pitch, -pitch_max, pitch_max);
    this->eye = eye;
    snapshot();
}

void PlayerController::step(const retroeng::TickInput& tick, float seconds,
                            const PlayerActions& a) {
    snapshot();
    landed_speed_ = 0.0f;
    bob_ = 0.0f;
    if (mover != nullptr && !noclip) {
        mover->step(*this, tick, seconds, a);
        return;
    }

    yaw -= tick.look_x * mouse_radians * look_scale();
    pitch = std::clamp(pitch - tick.look_y * mouse_radians * look_scale(),
                       -pitch_max, pitch_max);
    mouse_yaw_ = yaw - previous_yaw_;
    mouse_pitch_ = pitch - previous_pitch_;

    float fwd = 0.0f;
    float str = 0.0f;
    if (held(tick, a.forward)) fwd += 1.0f;
    if (held(tick, a.back)) fwd -= 1.0f;
    if (held(tick, a.right)) str += 1.0f;
    if (held(tick, a.left)) str -= 1.0f;
    // TURN LEFT / RIGHT turn the view on a ramp, or sidestep with SLIDE held.
    const float turn = (held(tick, a.turn_left) ? 1.0f : 0.0f) -
                       (held(tick, a.turn_right) ? 1.0f : 0.0f);
    if (turn != 0.0f && !held(tick, a.slide)) {
        turn_ramp_ = std::min(
            std::max(turn_ramp_, key_turn_start) + key_turn_accel * seconds,
            key_turn_max);
        yaw += turn * turn_ramp_ * seconds;
    } else {
        str -= turn;
        turn_ramp_ = 0.0f;
    }

    const float tilt = (held(tick, a.look_up) ? 1.0f : 0.0f) -
                       (held(tick, a.look_down) ? 1.0f : 0.0f);
    if (tilt != 0.0f) {
        // DOS turns by the rate, then raises it.
        const float rate = std::max(look_ramp_, key_look_start);
        pitch = std::clamp(pitch + tilt * rate * seconds, -pitch_max,
                           pitch_max);
        look_ramp_ = std::min(rate + key_look_accel * seconds, key_look_max);
    } else {
        look_ramp_ = 0.0f;
    }
    fwd = std::clamp(fwd - tick.move_y, -1.0f, 1.0f);
    str = std::clamp(str + tick.move_x, -1.0f, 1.0f);

    const bool crouch = !noclip && held(tick, a.crouch);
    if (!crouch) {
        eye = move_toward(eye, eye_height, crouch_rate * seconds);
    } else if (on_ground()) {
        // 0x12bf5d: he goes down only with his feet on the ground.
        eye = move_toward(eye, crouch_eye, crouch_rate * seconds);
    }

    // 0x12ae00: crouching or rising, every speed is zeroed.
    if (!noclip && eye != eye_height) {
        velocity = Vec3::zero();
        fwd = str = 0.0f;
    }
    const bool run = held(tick, a.run);
    if (noclip) {
        fly(seconds, fwd, str,
            (held(tick, a.jump) ? 1.0f : 0.0f) -
                (held(tick, a.crouch) ? 1.0f : 0.0f),
            run);
    } else {
        walk(seconds, fwd, str, run, held(tick, a.jump));
    }
}

bool PlayerController::on_ground() const {
    if (on_floor_) {
        return true;
    }

    // Not yet landed on a floor he is in the air: crouching there would take
    // the landing away.
    Hit hit;
    return velocity.y <= 0.0f &&
           world_->ground_probe(body_, position, ground_touch, hit) &&
           hit.normal.y < floor_min_y;
}

void PlayerController::push(const Vec3& speed) {
    shove_ += Vec3{speed.x, 0.0f, speed.z};
    velocity.y += speed.y;
    if (speed.y > 0.0f) {
        on_floor_ = false;
    }
}

void PlayerController::set_contact(bool on_floor, int floor_owner,
                                   std::optional<Vec3> floor_normal) {
    on_floor_ = on_floor;
    floor_owner_ = on_floor ? floor_owner : -1;
    floor_normal_ = floor_normal.value_or(Vec3::unit_y());
}

PlayerView PlayerController::view(float alpha, retroeng::Vec2 look) const {
    PlayerView v;
    v.eye = retroeng::lerp(previous_ + Vec3{0.0f, previous_eye_, 0.0f},
                           eye_position(), alpha);
    v.eye.y += previous_bob_ + (bob_ - previous_bob_) * alpha;
    // A vehicle (not noclip) turns the view itself: no late latch.
    const float scale = mouse_radians * look_scale();
    const retroeng::Vec2 latched = mover != nullptr && !noclip
                                       ? retroeng::Vec2{}
                                       : retroeng::Vec2{look.x * scale,
                                                        look.y * scale};
    v.yaw = previous_yaw_ + (yaw - previous_yaw_) * alpha +
            mouse_yaw_ * (1.0f - alpha) - latched.x;
    v.pitch = std::clamp(previous_pitch_ + (pitch - previous_pitch_) * alpha +
                             mouse_pitch_ * (1.0f - alpha) - latched.y,
                         -pitch_max, pitch_max);
    v.view = view_along(v.eye, direction(v.yaw, v.pitch), Vec3::unit_y());
    return v;
}

Vec3 PlayerController::direction(float yaw, float pitch) {
    return Vec3{-std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                -std::cos(yaw) * std::cos(pitch)};
}

void PlayerController::snapshot() {
    previous_ = position;
    previous_eye_ = eye;
    previous_bob_ = bob_;
    previous_yaw_ = yaw;
    previous_pitch_ = pitch;
    mouse_yaw_ = 0.0f;
    mouse_pitch_ = 0.0f;
}

bool PlayerController::held(const retroeng::TickInput& tick, int action) {
    return action >= 0 && tick.is_down(action);
}

float PlayerController::move_toward(float from, float to, float by) {
    return std::fabs(to - from) <= by ? to
                                      : from + (to - from > 0.0f ? 1.0f : -1.0f) * by;
}

void PlayerController::walk(float dt, float fwd, float str, bool run,
                            bool jump_held) {
    // The run modifier lifts the forward cap only; the sidestep has its own
    // pair.
    const float f =
        fwd * (fwd > 0.0f ? (run ? run_speed : walk_speed) : walk_speed);
    const float s = str * (run ? strafe_run_speed : strafe_speed);
    const Vec3 ahead{-std::sin(yaw), 0.0f, -std::cos(yaw)};
    const Vec3 side{std::cos(yaw), 0.0f, -std::sin(yaw)};
    const Vec3 want = (ahead * f + side * s) * (speed_scale() * class_speed);
    Vec3 h{velocity.x, 0.0f, velocity.z};
    const Vec3 gap = want - h;
    const float step_distance = accel_now() * dt;
    h = gap.length() <= step_distance ? want
                                      : h + gap.normalized() * step_distance;

    float vy = velocity.y;
    if (on_floor_) {
        vy = jump_held && eye == eye_height ? jump_now() : 0.0f;
    } else {
        vy -= gravity_now() * dt;
    }

    step_bob(dt, retroeng::dot(h, ahead), vy);

    // A blast's shove rides on the legs' speed for the move only.
    velocity = Vec3{h.x + shove_.x, vy, h.z + shove_.z};
    // Still under the slab edge he passed on a stair: the low body until the
    // full one is free again.
    const bool low = foot == FootRules::Dos &&
                     world_->overlaps(body_, position, low_slack) &&
                     !world_->overlaps(stair_body_, position, low_slack);
    if (low) {
        std::swap(body_, stair_body_);
    }
    position += collision::finite_push(*world_, body_, position, skin);
    const Vec3 before = position;
    const bool on_floor_before = on_floor_;
    const float fall_speed = -vy;
    move_and_slide(dt, on_floor_before);
    velocity -= shove_;
    if (on_floor_) {
        shove_ = Vec3::zero();
    }
    if (!on_floor_before && on_floor_) {
        landed_speed_ = std::max(0.0f, fall_speed);
        if (fall_speed > fall_safe_speed) {
            fall_damage += (fall_speed - fall_safe_speed) *
                           fall_points_per_unit;
        }
    }

    const float moving = h.length();
    const float wanted = want.length();
    if (on_floor_before && moving > 1.0f && on_wall_) {
        step_up(h, moving * dt);
    } else if (!on_floor_before && !on_floor_ && velocity.y <= 0.0f &&
               (on_wall_ || on_ceiling_) && wanted > 1.0f) {
        grab_ledge(want.normalized() * std::max(wanted * dt, step_probe));
    }

    if (low) {
        std::swap(body_, stair_body_);
    } else if (on_floor_before && moving > 1.0f) {
        pass_stair_edge(h, before, dt);
    }

    track_stuck(dt, want.length() > 1.0f,
                retroeng::distance(position, before));
}

// DOS puts the soldier a whole picture's way ahead and looks for room only
// there (FUN_0012b18c), so on a stair his head passes the edge of a slab that
// leaves one step a few units short. The port's ticks are shorter and stop at
// the edge: there the move is made again with a lower body (#107).
void PlayerController::pass_stair_edge(const Vec3& horizontal,
                                       const Vec3& before, float dt) {
    const auto gone = [&] {
        return Vec3{position.x - before.x, 0.0f, position.z - before.z}
            .length();
    };
    const float stopped_at = gone();
    if (foot != FootRules::Dos ||
        stopped_at > horizontal.length() * dt * 0.5f ||
        !stair_ahead(before, horizontal.normalized())) {
        return;
    }

    const PlayerController stopped = *this;
    std::swap(body_, stair_body_);
    position = before;
    velocity = horizontal;
    move_and_slide(dt, true);
    if (on_wall_) {
        step_up(horizontal, horizontal.length() * dt);
    }
    std::swap(body_, stair_body_);
    if (gone() <= stopped_at + skin) {
        *this = stopped;
    }
}

bool PlayerController::stair_ahead(const Vec3& feet, const Vec3& way) const {
    for (const float ahead : {0.0f, body_radius, 2.0f * body_radius}) {
        const Vec3 from =
            feet + way * ahead + Vec3{0.0f, dos_floor_snap, 0.0f};
        Hit hit;
        if (world_->raycast(from, -Vec3::unit_y(), 2.0f * dos_floor_snap,
                            hit) &&
            hit.normal.y >= floor_min_y &&
            std::fabs(hit.point.y - feet.y) > stair_min_rise) {
            return true;
        }
    }
    return false;
}

void PlayerController::step_bob(float dt, float forward_speed,
                                float vertical_speed) {
    if (head_bob == HeadBob::Off || forward_speed == 0.0f ||
        std::fabs(vertical_speed) > bob_still) {
        return;
    }

    bob_phase_ += forward_speed * bob_per_unit * dt;
    bob_phase_ -= std::floor(bob_phase_ / bob_stride) * bob_stride;
    // DOS's Y points down: its +6 is 6 under the eye.
    bob_ = -bob_height * std::sin(bob_phase_ * 2.0f * 3.14159274f / bob_stride);
}

// Detailed props can wedge the body off the floor (a crease between two steep
// faces, a vehicle's seat): pushing without progress lifts it 48 when there is
// room, else pushes it out along the contacts, and at last puts it back where
// it last walked freely.
void PlayerController::track_stuck(float dt, bool wants_move, float moved) {
    // Standing on a floor against a wall is not a wedge: the Godot port lifts
    // there too, and the lift then walks up the hills DOS's 40 rule keeps the
    // soldier off.
    if (wants_move && moved < 0.5f && !on_floor_) {
        stuck_time_ += dt;
    } else {
        stuck_time_ = 0.0f;
        if (moved > 2.0f && on_floor_) {
            good_time_ += dt;
            if (good_time_ > 0.5f) {
                good_time_ = 0.0f;
                last_good_ = position;
            }
        }
    }

    if (stuck_time_ < stuck_time) {
        return;
    }

    const Vec3 up{0.0f, 48.0f, 0.0f};
    {
        Hit hit;
        if (!world_->sweep(body_, position, up, hit)) {
            position += up;
            return;
        }
    }

    if (contact_normals_.length_squared() > 1e-4f) {
        const Vec3 push = contact_normals_.normalized() * 30.0f;
        Hit hit;
        if (!world_->sweep(body_, position, push, hit)) {
            position += push;
            return;
        }
    }

    if (stuck_time_ > stuck_reset_time && last_good_.has_value()) {
        position = *last_good_ + Vec3{0.0f, 10.0f, 0.0f};
        velocity = Vec3::zero();
        stuck_time_ = 0.0f;
    }
}

int PlayerController::hits(int owner) const {
    return static_cast<int>(
        std::count(hit_owners_.begin(), hit_owners_.end(), owner));
}

// Godot's move_and_slide for this body: move, slide along what stops it (a
// crease between two planes), floors by the slope limit, walls kept from being
// climbed while on the floor, then the floor snap.
void PlayerController::move_and_slide(float dt, bool on_floor_before) {
    Vec3 motion = velocity * dt;
    on_floor_ = on_wall_ = on_ceiling_ = false;
    contact_normals_ = Vec3::zero();
    hit_owners_.clear();
    Vec3 first_plane = Vec3::zero();
    // A body in the air that is not going up slides down a steep face but
    // never up it: DOS refuses a floor ahead past 40 deg unless the body is
    // rising (FUN_0012b18c). Sliding up it carried a soldier who left the
    // floor for a tick up 42-45 deg hills.
    const bool no_climb = !on_floor_before && velocity.y <= 0.0f;
    for (int i = 0; i < slide_iterations; i++) {
        const float len = motion.length();
        if (len < 1e-4f) {
            break;
        }

        Hit hit;
        if (!world_->sweep(body_, position, motion, hit)) {
            position += motion;
            break;
        }

        hit_owners_.push_back(hit.owner);
        const Vec3 dir = motion / len;
        const float traveled = std::max(hit.time * len - skin, 0.0f);
        position += dir * traveled;
        Vec3 n = hit.normal;
        contact_normals_ += n;
        if (n.y >= floor_min_y) {
            on_floor_ = true;
            floor_normal_ = n;
            floor_owner_ = hit.owner;
        } else if (n.y < -0.1f) {
            on_ceiling_ = true;
        } else {
            on_wall_ = true;
            wall_owner_ = hit.owner;
            if ((on_floor_before || on_floor_) && n.y > 0.0f) {
                // A slope too steep to stand on is a wall: never walked up.
                const Vec3 flat{n.x, 0.0f, n.z};
                n = flat.length_squared() > 1e-8f ? flat.normalized() : n;
            }
        }

        const Vec3 remaining = motion - dir * traveled;
        Vec3 slid;
        if (n.y >= floor_min_y) {
            // A walkable floor keeps the horizontal motion and only lifts it
            // onto the plane: DOS moves the feet across at the full speed and
            // re-finds the floor under them (FUN_0012b18c, probe 0x138d00),
            // terrain and meshes alike. Projecting onto the plane instead cost
            // cos^2 of the slope every tick.
            const Vec3 across{remaining.x, 0.0f, remaining.z};
            slid = Vec3{across.x,
                        -(n.x * across.x + n.z * across.z) / n.y,
                        across.z};
        } else {
            slid = remaining - n * retroeng::dot(remaining, n);
        }

        if (no_climb && !on_floor_ && slid.y > 0.0f) {
            slid.y = 0.0f;
        }

        if (i > 0 && retroeng::dot(slid, first_plane) < 0.0f) {
            // Into the previous plane again: follow the crease between the
            // two.
            const Vec3 crease = retroeng::cross(first_plane, n);
            slid = crease.length_squared() > 1e-8f
                       ? crease.normalized() *
                             retroeng::dot(remaining, crease.normalized())
                       : Vec3::zero();
        }

        // A floor takes only the fall (zeroed below); the walking speed stays.
        const float into = retroeng::dot(velocity, n);
        if (into < 0.0f && n.y < floor_min_y) {
            velocity -= n * into;
            if (no_climb && velocity.y > 0.0f) {
                velocity.y = 0.0f;
            }
        }

        first_plane = n;
        motion = slid;
    }

    Hit ground;
    if (!on_floor_ && on_floor_before && velocity.y <= 0.0f &&
        world_->ground_probe(body_, position,
                             foot == FootRules::Dos ? dos_floor_snap
                                                    : floor_snap,
                             ground) &&
        ground.normal.y >= floor_min_y) {
        position -= Vec3{0.0f, std::max(ground.time - skin, 0.0f), 0.0f};
        on_floor_ = true;
        floor_normal_ = ground.normal;
        floor_owner_ = ground.owner;
    }

    if (on_floor_ && velocity.y < 0.0f) {
        velocity.y = 0.0f;
    }
}

// Stair step: the same motion from up to the step higher (then the lower
// rises, for a sill under a low lintel), settled back onto a walkable floor
// above the feet. Nothing happens when every raised probe is blocked or finds
// no floor.
void PlayerController::step_up(const Vec3& horizontal, float advance) {
    const Vec3 fwd = horizontal.normalized() * std::max(advance, step_probe);
    const Vec3 start = position;
    const auto rise_from = [&](const auto& rises) {
        for (const float rise : rises) {
            if (step_up_from(start, fwd, rise)) {
                return;
            }
        }
    };
    if (foot == FootRules::Dos) {
        rise_from(dos_step_rises);
    } else {
        rise_from(step_rises);
    }
}

bool PlayerController::step_up_from(const Vec3& start, const Vec3& fwd,
                                    float height) {
    // 1. Rise as far as the height allows.
    Hit rise_hit;
    const float rise = travel(start, Vec3{0.0f, height, 0.0f}, rise_hit);
    if (rise < 4.0f) {
        return true;
    }

    Vec3 at = start + Vec3{0.0f, rise, 0.0f};
    // 2. Advance from up there; blocked means a wall at this height (a lower
    // rise may pass).
    const float fwd_length = fwd.length();
    Hit advance_hit;
    const float adv = travel(at, fwd, advance_hit);
    if (adv < step_probe * 0.5f) {
        return false;
    }

    at += fwd / fwd_length * adv;
    // 3. Drop back; it must land on a walkable floor above where the feet
    // started.
    const float drop = rise + 2.0f;
    Hit hit;
    if (!world_->sweep(body_, at, Vec3{0.0f, -drop, 0.0f}, hit) ||
        hit.normal.y < floor_min_y) {
        return true;
    }

    const Vec3 landing =
        at - Vec3{0.0f, std::max(hit.time * drop - skin, 0.0f), 0.0f};
    if (landing.y - start.y < 2.0f) {
        return true;
    }

    position = landing;
    velocity.y = 0.0f;
    on_floor_ = true;
    floor_normal_ = hit.normal;
    floor_owner_ = hit.owner;
    return true;
}

// DOS's floor re-find in the air (FUN_0012b18c, 0x12b6c0): from the apex on, a
// body stopped by a ledge's edge or underside stands on its top when that is
// walkable and at most ledge_rise above the feet one step ahead. The ledge's
// underside is no ceiling here (DOS ignores ceilings); the spot on top must be
// free.
void PlayerController::grab_ledge(const Vec3& fwd) {
    const Vec3 at = position + fwd + Vec3{0.0f, ledge_rise, 0.0f};
    // A NaN push (finite_push.h) is no free spot either.
    const Vec3 out = world_->depenetrate(body_, at, skin);
    if (!collision::finite(out) || out.length_squared() > 1e-6f) {
        return;
    }

    Hit hit;
    if (!world_->ground_probe(body_, at, ledge_rise, hit) ||
        hit.normal.y < floor_min_y) {
        return;
    }

    const Vec3 landing =
        at - Vec3{0.0f, std::max(hit.time - skin, 0.0f), 0.0f};
    if (landing.y - position.y < 2.0f) {
        return;
    }

    position = landing;
    velocity.y = 0.0f;
    on_floor_ = true;
    floor_normal_ = hit.normal;
    floor_owner_ = hit.owner;
}

float PlayerController::travel(const Vec3& from, const Vec3& motion,
                               Hit& hit) {
    hit = Hit{};
    const float len = motion.length();
    return world_->sweep(body_, from, motion, hit)
               ? std::max(hit.time * len - skin, 0.0f)
               : len;
}

void PlayerController::fly(float dt, float fwd, float str, float vert,
                           bool run) {
    const Vec3 look = direction(yaw, pitch);
    const Vec3 side{std::cos(yaw), 0.0f, -std::sin(yaw)};
    const Vec3 dir = look * fwd + side * str + Vec3::unit_y() * vert;
    velocity = Vec3::zero();
    on_floor_ = false;
    if (dir.length_squared() > 0.0f) {
        position += dir.normalized() * fly_speed * (run ? fly_run : 1.0f) * dt;
    }
}

}  // namespace skynet::player
