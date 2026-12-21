#include "gameplay/vehicles/vehicle_controller.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/game_zones.h"
#include "formats/map_file.h"
#include "gameplay/vehicles/ramming.h"
#include "core/view_matrix.h"
#include "retroeng/core/prof.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/intersect.h"
#include "world/collision/finite_push.h"

namespace skynet::vehicles {

namespace {

float lerp_f(float a, float b, float t) { return a + (b - a) * t; }

/// System.Numerics' Quaternion.CreateFromYawPitchRoll as a matrix (roll first,
/// then pitch, then yaw; row vectors).
retroeng::Mat4 yaw_pitch_roll(float yaw, float pitch, float roll) {
    return retroeng::Mat4::create_rotation_z(roll) *
           retroeng::Mat4::create_rotation_x(pitch) *
           retroeng::Mat4::create_rotation_y(yaw);
}

}  // namespace

VehicleController::VehicleController(retroeng::physics::CollisionWorld& world,
                                     player::PlayerController& body)
    : world_(&world), body_(body) {}

int VehicleController::engine_sound(missions::VehicleMode mode) {
    switch (mode) {
        case missions::VehicleMode::Jeep:
            return 69;
        case missions::VehicleMode::Hk:
            return 48;
        default:
            return -1;
    }
}

float VehicleController::ceiling_of(const formats::MapFile& map) {
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() == formats::MapEntityVariant::Sprite &&
            entity.is_marker() && entity.marker_type == 3) {
            return -(static_cast<float>(entity.y) + 0x10);
        }
    }
    return std::numeric_limits<float>::infinity();
}

void VehicleController::enter(missions::VehicleMode mode, bool entry_rise) {
    mode_ = mode;
    speed = 0.0f;
    wheel_ = 0.0f;
    tilt_pitch_ = tilt_roll_ = roll_ = 0.0f;
    yaw_rate_ = pitch_rate_ = 0.0f;
    hk_mouse_ = retroeng::Vec2{};
    hk_mouse_age_ = hk_mouse_hold_ = hk_mouse_ticks;
    aim_yaw = aim_pitch = 0.0f;
    dip_ = lean_ = 0.0f;
    engine_pitch_ = 1.0f;
    body_.velocity = retroeng::Vec3{};
    car_yaw = body_.yaw;
    if (mode == missions::VehicleMode::Foot) {
        body_.mover = nullptr;
        body_.eye = player::PlayerController::eye_height;
        body_.pitch = 0.0f;
        return;
    }

    body_.mover = this;
    if (mode == missions::VehicleMode::Jeep) {
        sphere_ = retroeng::physics::SphereBody(
            jeep_radius, {retroeng::Vec3{0.0f, jeep_radius, 0.0f}});
        body_.eye = jeep_eye;
        body_.pitch = 0.0f;
        seat_wheels();
    } else {
        sphere_ = retroeng::physics::SphereBody(
            hk_radius, {retroeng::Vec3{0.0f, hk_eye, 0.0f}});
        if (entry_rise) {
            // The marker's eye + 400; the body hangs hk_eye under it.
            body_.position += retroeng::Vec3{
                0.0f, body_.eye + hk_entry_rise - hk_eye, 0.0f};
        }

        body_.eye = hk_eye;
        body_.pitch =
            std::clamp(body_.pitch, -hk_pitch_max, hk_pitch_max);
    }

    snapshot();
}

void VehicleController::resume(float car_yaw_v, float aim_yaw_v,
                               float aim_pitch_v, float speed_v) {
    car_yaw = car_yaw_v;
    aim_yaw = aim_yaw_v;
    aim_pitch = aim_pitch_v;
    speed = speed_v;
    if (mode_ == missions::VehicleMode::Jeep) {
        seat_wheels();
    }
    snapshot();
}

void VehicleController::step(player::PlayerController& body,
                             const retroeng::TickInput& tick, float dt,
                             const player::PlayerActions& actions) {
    const auto zone = retroeng::Prof::zone(devtools::GameZones::vehicle);
    snapshot();
    float fwd = 0.0f;
    float str = 0.0f;
    if (held(tick, actions.forward)) {
        fwd += 1.0f;
    }
    if (held(tick, actions.back)) {
        fwd -= 1.0f;
    }
    if (held(tick, actions.right)) {
        str += 1.0f;
    }
    if (held(tick, actions.left)) {
        str -= 1.0f;
    }
    float turn = (held(tick, actions.turn_left) ? 1.0f : 0.0f) -
                 (held(tick, actions.turn_right) ? 1.0f : 0.0f);
    const bool slide = held(tick, actions.slide);
    if (turn != 0.0f && slide) {
        str -= turn;
        turn = 0.0f;
    }

    const float tilt = (held(tick, actions.look_up) ? 1.0f : 0.0f) -
                       (held(tick, actions.look_down) ? 1.0f : 0.0f);
    fwd = std::clamp(fwd - tick.move_y, -1.0f, 1.0f);
    str = std::clamp(str + tick.move_x, -1.0f, 1.0f);
    const float mouse_yaw = tick.look_x * player::PlayerController::mouse_radians;
    const float mouse_pitch =
        tick.look_y * player::PlayerController::mouse_radians;
    if (mode_ == missions::VehicleMode::Jeep) {
        mouse_yaw_ = -mouse_yaw;
        mouse_pitch_ = tilt_by(mouse_pitch);
        aim_yaw -= mouse_yaw;
        aim_pitch = std::clamp(
            aim_pitch - mouse_pitch +
                tilt * player::PlayerController::key_look_rate * dt,
            -jeep_aim_pitch, jeep_aim_pitch);
        car_yaw += turn * jeep_key_turn_rate * dt;
        drive(dt, fwd, str);
    } else {
        turn_hk(dt, turn, tilt, retroeng::Vec2{tick.look_x, tick.look_y});
        const float vert = (held(tick, actions.jump) ? 1.0f : 0.0f) -
                           (held(tick, actions.crouch) ? 1.0f : 0.0f);
        hover(dt, fwd, str, vert, held(tick, actions.run));
    }
}

// ------------------------------------------------------------------ jeep

void VehicleController::drive(float dt, float fwd_in, float str_in) {
    if (retroeng::distance(body_.position, last_pos_) > jeep_teleport) {
        seat_wheels();
    }

    pedals(dt, fwd_in, str_in);

    // DOS 0x135c95: the state a blocked move puts back, saved after the
    // pedals and before the wheel turns the heading.
    const retroeng::Vec3 pre_pos = body_.position;
    const float pre_yaw = car_yaw;
    const float pre_speed = speed;
    const std::array<Wheel, wheel_count> pre_wheels = wheels_;
    const Pose pre_pose = pose_;
    // Port: the meshes near the hull before the move (see the header).
    std::vector<HullTouch> before;
    hull_touches(pre_pos, pre_pose, jeep_hull_near, before);

    steer(dt);
    place_wheels();

    // DOS 0x135dec: the car moves by its speed in x/z alone.
    const retroeng::Vec3 ahead{-std::sin(car_yaw), 0.0f, -std::cos(car_yaw)};
    body_.position += ahead * (speed * dt);

    fall_wheels(dt);
    ground_wheels();
    settle_body();

    // DOS 0x136193: downhill pulls, uphill holds back while a wheel is down,
    // within the pedals' range.
    if (on_floor_) {
        speed = std::clamp(speed - jeep_accel * pose_.ahead.y * dt,
                           -jeep_reverse_speed, jeep_max_speed);
    }

    // DOS 0x13627e: a robot or a breakable first (ObjHit), then any mesh the
    // hull touches undoes the tick (0x135db4): the speed negated, the wheel
    // centred, sound 30.
    on_wall_ = false;
    const RamOutcome ram_outcome = ram_after_move(pre_pos, pre_yaw, dt);
    const bool rammed = ram_outcome == RamOutcome::Bounced ||
                        ram_outcome == RamOutcome::Stopped;
    if (rammed || (ram_outcome == RamOutcome::None &&
                   hull_blocked(before, pre_pos, pre_pose))) {
        if (!rammed) {
            if (sound) {
                sound(sound_crash);
            }
            speed = -pre_speed;
            wheel_ = 0.0f;
        }

        body_.position = pre_pos;
        car_yaw = pre_yaw;
        wheels_ = pre_wheels;
        pose_ = pre_pose;
        on_wall_ = true;
    }

    // A wheel on the ground has no vertical speed of the car's (DOS
    // 0x135f9b); in the air the car falls with its wheels.
    float fall = 0.0f;
    for (const Wheel& w : wheels_) {
        fall += w.vy / wheel_count;
    }
    body_.velocity = retroeng::Vec3{ahead.x * speed,
                                    on_floor_ ? 0.0f : fall,
                                    ahead.z * speed};
    body_.set_contact(on_floor_, floor_owner_, pose_.up);
    last_pos_ = body_.position;
    aim_view(dt);
}

void VehicleController::pedals(float dt, float fwd_in, float str_in) {
    // Throttle and brake need a rear wheel down (0x135727).
    bool pedal = false;
    if (rear_down_ > 0 && fwd_in > 0.1f) {
        // DOS 0x135744: the throttle whatever the sign (backing is gear 1,
        // 0x135c67); the nose rises by what it adds, less the settle.
        const float push =
            jeep_accel / std::max(1.0f, std::floor(speed / jeep_gear)) * dt;
        speed = std::min(speed + push, jeep_max_speed);
        dip_ = std::clamp(dip_ - (push - jeep_dip_settle * dt), -jeep_dip_max,
                          0.0f);
        skid_cooldown_ = 0.0f;
        pedal = true;
    } else if (rear_down_ > 0 && fwd_in < -0.1f) {
        if (speed > jeep_skid_speed) {
            skid_cooldown_ -= dt;
            if (skid_cooldown_ <= 0.0f) {
                skid_cooldown_ = 0.9f;
                if (sound) {
                    sound(sound_skid);
                }
            }
        }

        speed = std::max(speed - jeep_brake * dt, -jeep_reverse_speed);
        dip_ = std::min(dip_ + jeep_brake * dt / 2.0f, jeep_dip_max);
        pedal = true;
    }

    // The steering keys need a front wheel down (0x13588d).
    steered_ = front_down_ > 0 && std::fabs(str_in) > 0.1f;
    if (steered_) {
        wheel_ = std::clamp(wheel_ + str_in * jeep_wheel_rate * dt, -1.0f, 1.0f);
    }

    // Off the pedals with any wheel down the car coasts (0x13593c).
    if (pedal || !on_floor_) {
        return;
    }

    speed = move_toward(speed, 0.0f, jeep_drag * dt);
    dip_ = move_toward(dip_, 0.0f, jeep_dip_coast * dos_fps * dt);
    skid_cooldown_ = 0.0f;
}

void VehicleController::steer(float dt) {
    if (!steered_) {
        wheel_ = move_toward(wheel_, 0.0f, jeep_wheel_rate * dt);
    }

    if (front_down_ == 0) {
        return;
    }

    // DOS 0x135a7e: the wheel leans the view into the turn, more with speed;
    // above 21.45 u/s it turns the heading, reversed when backing.
    lean_ = -wheel_ * speed * jeep_lean;
    const float spd = std::fabs(speed);
    if (spd <= jeep_gear) {
        return;
    }

    const float rate =
        std::clamp(wheel_ * jeep_turn_k / spd, -jeep_turn_max, jeep_turn_max);
    car_yaw -= (speed < 0.0f ? -rate : rate) * dt;
}

void VehicleController::place_wheels() {
    // FL, FR, RL, RR: (-40, +70), (40, 70), (-40, -70), (40, -70) across and
    // ahead; each wheel keeps its own height.
    static constexpr std::array<float, wheel_count> across = {-1.0f, 1.0f,
                                                              -1.0f, 1.0f};
    static constexpr std::array<float, wheel_count> along = {1.0f, 1.0f, -1.0f,
                                                             -1.0f};
    const retroeng::Vec3 ahead{-std::sin(car_yaw), 0.0f, -std::cos(car_yaw)};
    const retroeng::Vec3 right{std::cos(car_yaw), 0.0f, -std::sin(car_yaw)};
    for (int i = 0; i < wheel_count; ++i) {
        const retroeng::Vec3 at = body_.position +
                                  right * (across[i] * jeep_track) +
                                  ahead * (along[i] * jeep_base);
        wheels_[i].at.x = at.x;
        wheels_[i].at.z = at.z;
    }
}

void VehicleController::fall_wheels(float dt) {
    for (Wheel& w : wheels_) {
        w.vy -= jeep_gravity * dt;
        w.at.y += w.vy * dt;
    }
}

void VehicleController::ground_wheels() {
    front_down_ = rear_down_ = 0;
    floor_owner_ = -1;
    for (int i = 0; i < wheel_count; ++i) {
        Wheel& w = wheels_[i];
        if (w.vy > 0.0f) {
            continue;  // a rising wheel lands only once it falls again
        }

        const std::optional<Ground> ground = ground_at(w.at);
        if (!ground || w.at.y > ground->y) {
            continue;
        }

        w.at.y = ground->y;
        w.vy = -w.vy * jeep_wheel_bounce;
        if (floor_owner_ < 0) {
            floor_owner_ = ground->owner;
        }
        (i < 2 ? front_down_ : rear_down_) += 1;
    }

    on_floor_ = front_down_ + rear_down_ > 0;
}

void VehicleController::settle_body() {
    const Wheel& fl = wheels_[0];
    const Wheel& fr = wheels_[1];
    const Wheel& rl = wheels_[2];
    const Wheel& rr = wheels_[3];

    // The higher diagonal carries the car; its side's pair gives the pitch,
    // the front pair the roll.
    const float a = (fl.at.y + rr.at.y) / 2.0f;
    const float b = (fr.at.y + rl.at.y) / 2.0f;
    const bool left = a > b;
    body_.position.y = left ? a : b;
    const retroeng::Vec3 ahead =
        (left ? fl.at - rl.at : fr.at - rr.at).normalized();
    const retroeng::Vec3 right = (fr.at - fl.at).normalized();
    pose_.ahead = ahead;
    pose_.right = right;
    pose_.up = retroeng::cross(right, ahead).normalized();
    pose_.pitch = std::asin(std::clamp(ahead.y, -1.0f, 1.0f));
    // 0x138a98: the roll out of the frame, the front pair over cos(pitch).
    const float cos_pitch = std::max(std::cos(pose_.pitch), 1e-4f);
    pose_.roll = std::asin(std::clamp(right.y / cos_pitch, -1.0f, 1.0f));
}

void VehicleController::seat_wheels() {
    for (Wheel& w : wheels_) {
        w.at = body_.position;
        w.vy = 0.0f;
    }

    place_wheels();
    ground_wheels();
    settle_body();
    last_pos_ = body_.position;
}

std::optional<VehicleController::Ground> VehicleController::ground_at(
    const retroeng::Vec3& at) const {
    const float top = at.y + jeep_terrain_reach;
    const float bottom = at.y - jeep_probe_under;
    std::vector<retroeng::physics::Triangle> triangles;
    world_->gather(retroeng::physics::Box{
                       retroeng::Vec3{at.x - 0.5f, bottom - 1.0f, at.z - 0.5f},
                       retroeng::Vec3{at.x + 0.5f, top + 1.0f, at.z + 0.5f}},
                   triangles);

    // The terrain counts at any height, a mesh top from 10 under the wheel
    // to 60 over it; the higher wins (0x138d00). A robot's faces count as a
    // mesh's: DOS makes its segments map records (0x13996e).
    const retroeng::Vec3 from{at.x, top + 1.0f, at.z};
    const retroeng::Vec3 down{0.0f, -1.0f, 0.0f};
    std::optional<Ground> best;
    for (const retroeng::physics::Triangle& triangle : triangles) {
        float distance = 0.0f;
        if (!retroeng::physics::intersect::ray(from, down, triangle,
                                               distance)) {
            continue;
        }

        const float y = from.y - distance;
        const bool terrain = triangle.owner == terrain_owner;
        if (!terrain && (y < bottom || y > at.y + jeep_step)) {
            continue;
        }
        if (!best || y > best->y) {
            best = Ground{y, triangle.owner};
        }
    }

    return best;
}

bool VehicleController::hull_blocked(const std::vector<HullTouch>& before,
                                     const retroeng::Vec3& pre_pos,
                                     const Pose& pre_pose) const {
    std::vector<HullTouch> now;
    hull_touches(body_.position, pose_, 0.0f, now);

    // A mesh near before the move is judged on the car's x/z travel alone:
    // the hull as it was, shifted. The wheels' new tilt may sink it a few
    // units (backing out from under an overhang lifts the nose).
    std::vector<HullTouch> shifted;
    const retroeng::Vec3 travel{body_.position.x - pre_pos.x, 0.0f,
                                body_.position.z - pre_pos.z};
    hull_touches(pre_pos + travel, pre_pose, 0.0f, shifted);

    for (const HullTouch& touch : now) {
        const HullTouch* was = find_touch(before, touch.owner);
        if (was == nullptr) {
            return true;  // DOS: a new touch blocks
        }

        const HullTouch* moved = find_touch(shifted, touch.owner);
        if (moved != nullptr &&
            moved->distance < was->distance - jeep_deeper_slop) {
            return true;
        }
    }
    return false;
}

const VehicleController::HullTouch* VehicleController::find_touch(
    const std::vector<HullTouch>& touches, int owner) {
    for (const HullTouch& touch : touches) {
        if (touch.owner == owner) {
            return &touch;
        }
    }
    return nullptr;
}

void VehicleController::hull_touches(const retroeng::Vec3& at,
                                     const Pose& pose, float extra,
                                     std::vector<HullTouch>& into) const {
    into.clear();
    std::vector<retroeng::physics::Triangle> triangles;
    const float r = jeep_hull_radius + extra;
    for (const float ahead : jeep_hull_ahead) {
        const retroeng::Vec3 centre = at + pose.right * jeep_hull_right +
                                      pose.up * jeep_hull_up +
                                      pose.ahead * ahead;
        const retroeng::Vec3 reach{r, r, r};
        triangles.clear();
        world_->gather(retroeng::physics::Box{centre - reach, centre + reach},
                       triangles);
        for (const retroeng::physics::Triangle& t : triangles) {
            if (t.owner < 0) {
                continue;  // the terrain is the wheels' alone
            }

            const retroeng::Vec3 p =
                retroeng::physics::intersect::closest_point(centre, t.a, t.b,
                                                            t.c);
            const float d = retroeng::distance(p, centre);
            if (d >= r) {
                continue;
            }

            // One entry per mesh: its nearest sphere centre.
            const auto known = std::find_if(
                into.begin(), into.end(),
                [&t](const HullTouch& h) { return h.owner == t.owner; });
            if (known == into.end()) {
                into.push_back(HullTouch{t.owner, d});
            } else {
                known->distance = std::min(known->distance, d);
            }
        }
    }
}

void VehicleController::aim_view(float dt) {
    // ORIGINAL: the wheels' angles whole (0x1361e1); ENHANCED eases toward a
    // part of them.
    if (tilt == JeepTilt::Dos) {
        tilt_pitch_ = pose_.pitch;
        tilt_roll_ = pose_.roll;
    } else {
        const float k = std::clamp(dt * jeep_tilt_rate, 0.0f, 1.0f);
        tilt_pitch_ = lerp_f(tilt_pitch_, pose_.pitch * jeep_soft_pitch, k);
        tilt_roll_ = lerp_f(tilt_roll_, pose_.roll * jeep_soft_roll, k);
    }

    // The camera is the turret: the aim turns it, the cab tilts it with the
    // ground, the pedals pitch it and the wheel leans it (DOS 0x1361c2,
    // 0x1361e1; nothing shakes it).
    body_.yaw = car_yaw + aim_yaw;
    body_.pitch = aim_pitch + tilt_pitch_ - dip_ * dos_angle;
    roll_ = tilt_roll_ + lean_ * dos_angle;
    body_.eye = jeep_eye;

    // DOS 0x135d94: the engine follows the speed, freer in the air.
    const float revs =
        std::fabs(speed) * (on_floor_ ? 1.0f : jeep_engine_free);
    engine_pitch_ = (jeep_engine_idle + revs * jeep_engine_revs) /
                    dos_pitch_unit;
}

RamOutcome VehicleController::ram_after_move(const retroeng::Vec3& pre_pos,
                                             float pre_yaw, float dt) {
    if (ram == nullptr) {
        return RamOutcome::None;
    }

    const RamOutcome outcome =
        ram->check(pre_pos, pre_yaw, body_.position, car_yaw, speed, dt);
    switch (outcome) {
        case RamOutcome::DroveThrough:
            if (sound) {
                sound(sound_crash);
            }
            speed *= Ramming::drive_on_factor;
            return outcome;
        case RamOutcome::Bounced:
        case RamOutcome::Stopped:
            if (outcome == RamOutcome::Bounced && sound) {
                sound(sound_crash);
            }

            // Back where the move started; a bounce negates the speed
            // (0x1355c5) and centres the wheel (0x1355d1), a repeat touch only
            // stops the car.
            body_.position = pre_pos;
            car_yaw = pre_yaw;
            speed = outcome == RamOutcome::Bounced ? -speed : 0.0f;
            if (outcome == RamOutcome::Bounced) {
                wheel_ = 0.0f;
            }

            body_.velocity.x = 0.0f;
            body_.velocity.z = 0.0f;
            return outcome;
        default:
            return outcome;
    }
}

// ------------------------------------------------------------------ HK

void VehicleController::hover(float dt, float fwd_in, float str_in, float vert,
                              bool run) {
    const retroeng::Vec3 look =
        player::PlayerController::direction(body_.yaw, body_.pitch);
    const retroeng::Vec3 right{std::cos(body_.yaw), 0.0f, -std::sin(body_.yaw)};
    const float thrust = fwd_in * (fwd_in > 0.0f ? hk_speed : hk_back_speed);
    const float side = str_in * (run ? hk_strafe_run : hk_strafe);
    const retroeng::Vec3 want = look * thrust + right * side +
                                retroeng::Vec3::unit_y() * (vert * hk_climb);
    const float demand = std::fabs(fwd_in) + std::fabs(str_in) +
                         std::fabs(vert);
    const float accel =
        demand > 0.0f
            ? (hk_accel * std::fabs(fwd_in) + hk_strafe_accel * std::fabs(str_in) +
               hk_climb_accel * std::fabs(vert)) /
                  demand
            : hk_accel;
    retroeng::Vec3 v = body_.velocity;
    const retroeng::Vec3 gap = want - v;
    const float step = accel * dt;
    v = gap.length() <= step ? want : v + gap.normalized() * step;

    const float cap_y = ceiling - body_.eye;
    if (body_.position.y >= cap_y && v.y > 0.0f) {
        v.y = 0.0f;  // the stick cannot climb past it
    }

    body_.velocity = v;
    body_.position +=
        collision::finite_push(*world_, sphere_, body_.position, skin);
    const retroeng::Vec3 was = body_.position;
    move_and_slide(dt);
    clamp_to_ceiling(was);
}

void VehicleController::turn_hk(float dt, float turn, float tilt,
                                retroeng::Vec2 mouse) {
    // A mouse move sets the target (pixels a DOS frame x 16 2048ths a
    // second), else the keys do. DOS read the mouse once a picture; here a
    // slow picture leaves ticks without motion, which would slew the turn
    // back to nothing (#110). So a move spreads over the ticks since the one
    // before it and holds as long.
    hk_mouse_age_ = std::min(hk_mouse_age_ + 1, hk_mouse_ticks);
    if (mouse.x != 0.0f || mouse.y != 0.0f) {
        const float share = 1.0f / static_cast<float>(hk_mouse_age_);
        hk_mouse_ = retroeng::Vec2{mouse.x * share, mouse.y * share};
        hk_mouse_hold_ = hk_mouse_age_;
        hk_mouse_age_ = 0;
    } else if (hk_mouse_age_ >= hk_mouse_hold_) {
        hk_mouse_ = retroeng::Vec2{};
    }
    mouse = hk_mouse_;
    const float per_pixel =
        hk_mouse_rate * player::PlayerController::mouse_radians / (dt * dos_fps);
    const float want_yaw =
        mouse.x != 0.0f ? -mouse.x * per_pixel : turn * hk_turn_rate;
    const float want_pitch =
        mouse.y != 0.0f ? -mouse.y * per_pixel : tilt * hk_turn_rate;
    const float slew = hk_rate_slew * dt;
    yaw_rate_ = std::clamp(move_toward(yaw_rate_, want_yaw, slew),
                           -hk_turn_rate, hk_turn_rate);
    pitch_rate_ = std::clamp(move_toward(pitch_rate_, want_pitch, slew),
                             -hk_turn_rate, hk_turn_rate);
    body_.yaw += yaw_rate_ * dt;
    body_.pitch = std::clamp(body_.pitch + pitch_rate_ * dt, -hk_pitch_max,
                             hk_pitch_max);

    // The bank into the turn.
    float bank = yaw_rate_ * hk_bank_share;
    if (std::fabs(bank) < hk_bank_min) {
        bank = 0.0f;
    }
    roll_ = move_toward(roll_, bank, hk_bank_slew * dt);
}

void VehicleController::clamp_to_ceiling(const retroeng::Vec3& was) {
    const float cap_y = ceiling - body_.eye;
    if (std::isinf(ceiling) || body_.position.y <= cap_y) {
        return;
    }

    retroeng::Vec3 v = body_.velocity;
    if (v.y > 0.0f) {
        v.y = 0.0f;
    }

    body_.position.y = cap_y;
    if (world_->overlaps(sphere_, body_.position)) {
        body_.position =
            retroeng::Vec3{was.x, std::min(was.y, cap_y), was.z};
        v = retroeng::Vec3{-v.x * 0.25f, std::min(v.y, 0.0f), -v.z * 0.25f};
    }

    body_.velocity = v;
}

// ------------------------------------------------------------------ the move

void VehicleController::move_and_slide(float dt) {
    retroeng::Vec3 motion = body_.velocity * dt;
    retroeng::Vec3 velocity = body_.velocity;
    on_wall_ = false;
    retroeng::Vec3 first_plane;
    for (int i = 0; i < slide_iterations; ++i) {
        const float len = motion.length();
        if (len < 1e-4f) {
            break;
        }

        retroeng::physics::Hit hit;
        if (!world_->sweep(sphere_, body_.position, motion, hit)) {
            body_.position += motion;
            break;
        }

        const retroeng::Vec3 dir = motion / len;
        const float travel = std::max(hit.time * len - skin, 0.0f);
        body_.position += dir * travel;
        const retroeng::Vec3 n = hit.normal;
        if (n.y > -0.1f) {
            on_wall_ = true;
        }

        const retroeng::Vec3 remaining = motion - dir * travel;
        retroeng::Vec3 slid = remaining - n * retroeng::dot(remaining, n);
        if (i > 0 && retroeng::dot(slid, first_plane) < 0.0f) {
            const retroeng::Vec3 crease = retroeng::cross(first_plane, n);
            slid = crease.length_squared() > 1e-8f
                       ? crease.normalized() *
                             retroeng::dot(remaining, crease.normalized())
                       : retroeng::Vec3{};
        }

        const float into = retroeng::dot(velocity, n);
        if (into < 0.0f) {
            velocity -= n * into;
        }

        first_plane = n;
        motion = slid;
    }

    on_floor_ = false;
    body_.velocity = velocity;
    body_.set_contact(false, -1, retroeng::Vec3::unit_y());
}

// ------------------------------------------------------------------ the view

VehicleView VehicleController::view(float alpha, retroeng::Vec2 look) const {
    VehicleView out;
    out.eye = retroeng::lerp(prev_pos_ + retroeng::Vec3{0.0f, prev_eye_, 0.0f},
                             body_.eye_position(), alpha);
    const retroeng::Vec2 turn = aim(alpha, look);
    const retroeng::Mat4 rotation =
        yaw_pitch_roll(turn.x, turn.y, lerp_f(prev_roll_, roll_, alpha));
    out.forward =
        rotation.transform_direction(retroeng::Vec3{0.0f, 0.0f, -1.0f});
    out.up = rotation.transform_direction(retroeng::Vec3::unit_y());
    out.view = view_along(out.eye, out.forward, out.up);
    return out;
}

retroeng::Mat4 VehicleController::cockpit_world(float alpha,
                                                retroeng::Vec2 look) const {
    const retroeng::Vec3 pos = retroeng::lerp(prev_pos_, body_.position, alpha);
    const float eye = lerp_f(prev_eye_, body_.eye, alpha);
    if (mode_ == missions::VehicleMode::Jeep) {
        return retroeng::Mat4::create_translation(cockpit_offset(mode_)) *
               yaw_pitch_roll(
                   0.0f,
                   lerp_f(prev_tilt_pitch_ - prev_dip_ * dos_angle,
                          tilt_pitch_ - dip_ * dos_angle, alpha),
                   lerp_f(prev_tilt_roll_ + prev_lean_ * dos_angle,
                          tilt_roll_ + lean_ * dos_angle, alpha)) *
               retroeng::Mat4::create_translation(
                   retroeng::Vec3{0.0f, eye, 0.0f}) *
               retroeng::Mat4::create_rotation_y(
                   lerp_f(prev_car_yaw_, car_yaw, alpha)) *
               retroeng::Mat4::create_translation(pos);
    }

    const retroeng::Vec2 turn = aim(alpha, look);
    return retroeng::Mat4::create_translation(cockpit_offset(mode_)) *
           yaw_pitch_roll(turn.x, turn.y, lerp_f(prev_roll_, roll_, alpha)) *
           retroeng::Mat4::create_translation(pos +
                                              retroeng::Vec3{0.0f, eye, 0.0f});
}

const char* VehicleController::cockpit_model(missions::VehicleMode mode) {
    switch (mode) {
        case missions::VehicleMode::Jeep:
            return "HUMMER.3D";
        case missions::VehicleMode::Hk:
            return "HKCOCKPT.3D";
        default:
            return "";
    }
}

retroeng::Vec3 VehicleController::cockpit_offset(missions::VehicleMode mode) {
    switch (mode) {
        case missions::VehicleMode::Jeep:
            return retroeng::Vec3{26.0f, -22.0f, -8.0f};
        case missions::VehicleMode::Hk:
            return retroeng::Vec3{0.0f, -4.0f, -16.0f};
        default:
            return retroeng::Vec3{};
    }
}

retroeng::Vec2 VehicleController::aim(float alpha, retroeng::Vec2 look) const {
    const float yaw = lerp_f(prev_view_yaw_, body_.yaw, alpha) +
                      mouse_yaw_ * (1.0f - alpha);
    const float pitch = lerp_f(prev_view_pitch_, body_.pitch, alpha) +
                        mouse_pitch_ * (1.0f - alpha);
    // The HK's mouse only asks for a turn rate: nothing to late-latch.
    if (mode_ == missions::VehicleMode::Hk) {
        return retroeng::Vec2{yaw, pitch};
    }

    const float mouse = player::PlayerController::mouse_radians;
    return retroeng::Vec2{yaw - look.x * mouse, pitch + tilt_by(look.y * mouse)};
}

float VehicleController::tilt_by(float by) const {
    if (mode_ == missions::VehicleMode::Jeep) {
        return std::clamp(aim_pitch - by, -jeep_aim_pitch, jeep_aim_pitch) -
               aim_pitch;
    }
    return std::clamp(body_.pitch - by, -hk_pitch_max, hk_pitch_max) -
           body_.pitch;
}

void VehicleController::snapshot() {
    mouse_yaw_ = 0.0f;
    mouse_pitch_ = 0.0f;
    prev_pos_ = body_.position;
    prev_eye_ = body_.eye;
    prev_car_yaw_ = car_yaw;
    prev_view_yaw_ = body_.yaw;
    prev_view_pitch_ = body_.pitch;
    prev_roll_ = roll_;
    prev_tilt_pitch_ = tilt_pitch_;
    prev_tilt_roll_ = tilt_roll_;
    prev_dip_ = dip_;
    prev_lean_ = lean_;
}

bool VehicleController::held(const retroeng::TickInput& tick, int action) {
    return action >= 0 && tick.is_down(action);
}

float VehicleController::move_toward(float from, float to, float by) {
    return std::fabs(to - from) <= by ? to : from + std::copysign(by, to - from);
}

}  // namespace skynet::vehicles
