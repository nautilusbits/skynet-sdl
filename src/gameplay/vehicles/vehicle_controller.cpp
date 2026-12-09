#include "gameplay/vehicles/vehicle_controller.h"

#include <algorithm>
#include <cmath>

#include "core/game_zones.h"
#include "formats/map_file.h"
#include "gameplay/vehicles/ramming.h"
#include "core/view_matrix.h"
#include "retroeng/core/prof.h"
#include "retroeng/physics/collision_world.h"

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
    } else {
        sphere_ = retroeng::physics::SphereBody(
            hk_radius, {retroeng::Vec3{0.0f, hk_radius, 0.0f}});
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
    mouse_yaw_ = -mouse_yaw;
    mouse_pitch_ = tilt_by(mouse_pitch);
    if (mode_ == missions::VehicleMode::Jeep) {
        aim_yaw -= mouse_yaw;
        aim_pitch = std::clamp(
            aim_pitch - mouse_pitch +
                tilt * player::PlayerController::key_look_rate * dt,
            -jeep_aim_pitch, jeep_aim_pitch);
        car_yaw += turn * jeep_key_turn_rate * dt;
        drive(dt, fwd, str);
    } else {
        body.yaw += turn * hk_turn_rate * dt - mouse_yaw;
        body.pitch = std::clamp(
            body.pitch - mouse_pitch +
                tilt * player::PlayerController::key_look_rate * dt,
            -hk_pitch_max, hk_pitch_max);
        const float vert = (held(tick, actions.jump) ? 1.0f : 0.0f) -
                           (held(tick, actions.crouch) ? 1.0f : 0.0f);
        hover(dt, fwd, str, vert, held(tick, actions.run));
    }
}

// ------------------------------------------------------------------ jeep

void VehicleController::drive(float dt, float fwd_in, float str_in) {
    // The state a ram puts back: taken before the wheel turns the heading, as
    // DOS saves it (0x237b4) before 0x135201 steers.
    const retroeng::Vec3 pre_pos = body_.position;
    const float pre_yaw = car_yaw;
    const bool grounded = on_floor_;
    wheel_ = std::fabs(str_in) > 0.1f
                 ? std::clamp(wheel_ + str_in * jeep_wheel_rate * dt, -1.0f,
                              1.0f)
                 : move_toward(wheel_, 0.0f, jeep_wheel_rate * dt);
    const float spd = std::fabs(speed);
    if (grounded && spd > jeep_gear) {
        const float rate =
            std::clamp(wheel_ * jeep_turn_k / spd, -jeep_turn_max,
                       jeep_turn_max);
        car_yaw -= (speed < 0.0f ? -rate : rate) * dt;
    }

    const retroeng::Vec3 ahead{-std::sin(car_yaw), 0.0f, -std::cos(car_yaw)};
    if (grounded) {
        if (fwd_in > 0.1f) {
            // DOS 0x135744: the throttle whatever the sign (backing is gear
            // 1, 0x135c67); the nose rises by what it adds, less the settle.
            const float push =
                jeep_accel / std::max(1.0f, std::floor(speed / jeep_gear)) * dt;
            speed = std::min(speed + push, jeep_max_speed);
            dip_ = std::clamp(dip_ - (push - jeep_dip_settle * dt),
                              -jeep_dip_max, 0.0f);
            skid_cooldown_ = 0.0f;
        } else if (fwd_in < -0.1f) {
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
        } else {
            speed = move_toward(speed, 0.0f, jeep_drag * dt);
            dip_ = move_toward(dip_, 0.0f, jeep_dip_coast * dos_fps * dt);
            skid_cooldown_ = 0.0f;
        }

        // DOS 0x135a7e: the wheel leans the view into the turn, more with
        // speed.
        lean_ = -wheel_ * speed * jeep_lean;

        // Downhill pulls, uphill holds back: 1148*sin of the slope along the
        // heading, within the pedals' range (DOS 0x136193).
        speed = std::clamp(
            speed +
                jeep_accel * retroeng::dot(body_.floor_normal(), ahead) * dt,
            -jeep_reverse_speed, jeep_max_speed);
    }

    const float vy = grounded ? 0.0f : body_.velocity.y - jeep_gravity * dt;
    body_.velocity =
        retroeng::Vec3{ahead.x * speed, vy, ahead.z * speed};
    body_.position += world_->depenetrate(sphere_, body_.position, skin);
    const retroeng::Vec3 before = body_.position;
    move_and_slide(dt, grounded, jeep_floor_min_y);
    if (on_floor_) {
        // DOS 0x135f9b: landing zeroes the wheel's fall; nothing throws the
        // car up off a ramp.
        body_.velocity.y = 0.0f;
    }

    const bool rammed = ram_after_move(pre_pos, pre_yaw, dt);
    if (!rammed && std::fabs(speed) > jeep_bounce_speed && on_wall_ &&
        retroeng::distance(body_.position, before) <
            std::fabs(speed) * dt * 0.2f) {
        // A wall throws the car back at the speed it came in with; the wheel
        // snaps straight.
        if (sound) {
            sound(sound_crash);
        }
        speed = -speed;
        wheel_ = 0.0f;
    }

    // The cab tilts with the ground: pitch along the heading, roll across it.
    // A positive roll lifts the right side, so a floor falling to the right
    // (n.right > 0) rolls negative. DOS (0x136045) takes it from the wheels'
    // heights touching or not: hopping down a slope the nose follows the
    // ground below; in a real flight the tilt holds.
    const std::optional<retroeng::Vec3> ground =
        on_floor_ ? std::optional<retroeng::Vec3>(body_.floor_normal())
                  : ground_below();
    if (ground) {
        const retroeng::Vec3 n = *ground;
        const retroeng::Vec3 right{std::cos(car_yaw), 0.0f, -std::sin(car_yaw)};
        const float want_pitch =
            std::asin(std::clamp(retroeng::dot(n, -ahead), -1.0f, 1.0f)) *
            0.85f;
        const float want_roll =
            -std::asin(std::clamp(retroeng::dot(n, right), -1.0f, 1.0f)) *
            0.7f;
        const float k = std::clamp(dt * jeep_tilt_rate, 0.0f, 1.0f);
        tilt_pitch_ = lerp_f(tilt_pitch_, want_pitch, k);
        tilt_roll_ = lerp_f(tilt_roll_, want_roll, k);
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

std::optional<retroeng::Vec3> VehicleController::ground_below() const {
    retroeng::physics::Hit ground;
    if (!world_->ground_probe(sphere_, body_.position, jeep_wheel_reach,
                              ground) ||
        ground.normal.y < jeep_floor_min_y) {
        return std::nullopt;
    }
    return ground.normal;
}

bool VehicleController::ram_after_move(const retroeng::Vec3& pre_pos,
                                       float pre_yaw, float dt) {
    if (ram == nullptr) {
        return false;
    }

    const RamOutcome outcome =
        ram->check(pre_pos, pre_yaw, body_.position, car_yaw, speed, dt);
    switch (outcome) {
        case RamOutcome::DroveThrough:
            if (sound) {
                sound(sound_crash);
            }
            speed *= Ramming::drive_on_factor;
            return false;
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
            return true;
        default:
            return false;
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
    body_.position += world_->depenetrate(sphere_, body_.position, skin);
    const retroeng::Vec3 was = body_.position;
    move_and_slide(dt, false, std::nullopt);
    clamp_to_ceiling(was);
    roll_ = 0.0f;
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

namespace {

/// The rest of a move onto a floor: its x/z kept, lifted onto the plane. DOS
/// (0x135dec) moves the car by its speed in x/z alone and the wheels land on
/// the ground there (0x135f71), so a slope costs no ground speed (a slide
/// along it would lose cos^2 of it).
retroeng::Vec3 climb(const retroeng::Vec3& remaining, const retroeng::Vec3& n) {
    const retroeng::Vec3 flat{remaining.x, 0.0f, remaining.z};
    return flat + retroeng::Vec3::unit_y() * (-retroeng::dot(flat, n) / n.y);
}

}  // namespace

void VehicleController::move_and_slide(float dt, bool on_floor_before,
                                       std::optional<float> floor_min_y) {
    retroeng::Vec3 motion = body_.velocity * dt;
    retroeng::Vec3 velocity = body_.velocity;
    bool on_floor = false;
    retroeng::Vec3 floor_normal = retroeng::Vec3::unit_y();
    int floor_owner = -1;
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
        const bool floor = floor_min_y && n.y >= *floor_min_y;
        if (floor) {
            on_floor = true;
            floor_normal = n;
            floor_owner = hit.owner;
        } else if (n.y > -0.1f) {
            on_wall_ = true;
        }

        const retroeng::Vec3 remaining = motion - dir * travel;
        retroeng::Vec3 slid = floor ? climb(remaining, n)
                                    : remaining - n * retroeng::dot(remaining, n);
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

    // DOS 0x135f71: a wheel never snaps down, it lands when gravity brings
    // it to the ground: the car keeps the floor only within a DOS frame's
    // fall, so it flies off an edge or a steep drop.
    const float fall = skin + jeep_gravity / (dos_fps * dos_fps);
    if (floor_min_y && !on_floor && on_floor_before && velocity.y <= 0.0f) {
        retroeng::physics::Hit ground;
        if (world_->ground_probe(sphere_, body_.position, fall, ground) &&
            ground.normal.y >= *floor_min_y) {
            body_.position -=
                retroeng::Vec3{0.0f, std::max(ground.time - skin, 0.0f), 0.0f};
            on_floor = true;
            floor_normal = ground.normal;
            floor_owner = ground.owner;
        }
    }

    if (on_floor && velocity.y < 0.0f) {
        velocity.y = 0.0f;
    }

    on_floor_ = on_floor;
    body_.velocity = velocity;
    body_.set_contact(on_floor, floor_owner, floor_normal);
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
           yaw_pitch_roll(turn.x, turn.y, 0.0f) *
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
