// Port of SkyNet.Game/Net/BotRide.cs: a bot's jeep or HK driven as a human
// drives it (see bot_ride.h).

#include "net/bot_ride.h"

#include "net/bot_path.h"

#include "gameplay/vehicles/vehicle_guns.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace skynet::net {

namespace {

using retroeng::Vec3;

constexpr float tau = 6.28318530717958647692f;
constexpr float pi = 3.14159265358979323846f;

/// The heights the HK reads the ground at, ahead along its flight (and right
/// under).
constexpr float ground_ahead[] = {0.0f, 400.0f, 900.0f};
/// The HK's sideways tries when the way ahead is shut (radians off the heading).
constexpr float detours[] = {1.0f, -1.0f, 1.8f, -1.8f};

float wrap(float a) {
    a = std::fmod(a, tau);
    return a > pi ? a - tau : (a < -pi ? a + tau : a);
}

float flat_length(const Vec3& v) { return std::hypot(v.x, v.z); }

Vec3 ahead_of(float yaw) { return Vec3{-std::sin(yaw), 0.0f, -std::cos(yaw)}; }

float yaw_of(const Vec3& d) { return std::atan2(-d.x, -d.z); }

/// The heading turn (0..pi) from leg `a` to leg `b`.
float turn_between(const Vec3& a, const Vec3& b) {
    const float a_squared = a.x * a.x + a.z * a.z;
    const float b_squared = b.x * b.x + b.z * b.z;
    if (a_squared < 1.0f || b_squared < 1.0f) {
        return 0.0f;
    }

    const float dot = (a.x * b.x + a.z * b.z) /
                      std::sqrt(a_squared * b_squared);
    return std::acos(std::clamp(dot, -1.0f, 1.0f));
}

}  // namespace

const player::PlayerActions& BotRide::keys() {
    static const player::PlayerActions actions = [] {
        player::PlayerActions made;
        made.forward = -1;
        made.back = -1;
        made.left = -1;
        made.right = -1;
        made.run = 0;
        made.jump = 1;
        made.crouch = 2;
        return made;
    }();
    return actions;
}

BotRide::BotRide(player::PlayerController& body,
                 retroeng::physics::CollisionWorld& world,
                 const weapons::WeaponTable& table, const BotRides& rides,
                 float turret_rate)
    : body_(body),
      world_(world),
      table_(table),
      ceiling_(rides.ceiling),
      turret_rate_(turret_rate),
      controller_(world, body) {
    if (rides.jeep) {
        nav_ = std::make_unique<navigation::NavQuery>(rides.jeep);
    }
    controller_.ceiling = rides.ceiling;
    controller_.sound = [this](int id) {
        // A wall bounce or a ram.
        if (id == vehicles::VehicleController::sound_crash) {
            ++bounces_;
        }
    };
}

bool BotRide::stuck_long() const {
    int recent = 0;
    for (const float at : stuck_at_) {
        if (clock_ - at <= stuck_long_window) {
            ++recent;
        }
    }
    return recent >= stuck_long_count;
}

bool BotRide::landed() const {
    if (!riding()) {
        return false;
    }
    retroeng::physics::Hit hit;
    return world_.raycast(body_.position + Vec3{0.0f, 5.0f, 0.0f},
                          Vec3{0.0f, -1.0f, 0.0f}, landed_gap + 5.0f, hit);
}

std::vector<Vec3> BotRide::path() const {
    if (corner_ >= static_cast<int>(corners_.size())) {
        return {};
    }
    return std::vector<Vec3>(corners_.begin() + corner_, corners_.end());
}

void BotRide::enter(missions::VehicleMode mode, float yaw) {
    body_.yaw = yaw;
    controller_.enter(mode);
    if (ram_ != nullptr) {
        ram_->reset();
    }
    corners_.clear();
    path_to_.reset();
    stuck_at_.clear();
    reverse_t_ = 0.0f;
    check_t_ = 0.0f;
    backing_ = false;
    back_t_ = 0.0f;
    back_wait_ = 0.0f;
    check_at_ = body_.position;
    energy_ = energy_start;
    touching_ = false;
}

bool BotRide::on_mesh(const Vec3& at, const Vec3& reach) const {
    if (!nav_) {
        return true;
    }
    Vec3 on_mesh;
    return nav_->nearest(at, reach, on_mesh);
}

void BotRide::leave() {
    controller_.enter(missions::VehicleMode::Foot);
    corners_.clear();
    path_to_.reset();
}

// --------------------------------------------------------------------- guns

bool BotRide::spend(const weapons::WeaponRecord& record) {
    if (record.pool != vehicles::VehicleGuns::energy_pool) {
        return true;
    }

    if (energy_ < static_cast<float>(record.cost)) {
        return false;
    }

    energy_ -= static_cast<float>(record.cost);
    return true;
}

void BotRide::recharge(float dt) {
    const int max = static_cast<int>(
        table_.pools.size() > static_cast<std::size_t>(
                                  vehicles::VehicleGuns::energy_pool)
            ? table_.pools[static_cast<std::size_t>(
                               vehicles::VehicleGuns::energy_pool)]
                  .max
            : 1000);
    energy_ = std::min(static_cast<float>(max),
                       energy_ + vehicles::VehicleGuns::regen_per_second * dt);
}

// ----------------------------------------------------------------- one tick

void BotRide::drive(float dt, const std::optional<Vec3>& goal,
                    const std::optional<Vec3>& aim, RideStyle style) {
    clock_ += dt;
    seconds_ += dt;
    recharge(dt);
    if (mode() == missions::VehicleMode::Jeep) {
        jeep(dt, goal, aim, style);
        return;
    }

    hk(dt, goal, aim, style);
}

// --------------------------------------------------------------------- jeep

void BotRide::jeep(float dt, const std::optional<Vec3>& goal,
                   const std::optional<Vec3>& aim, RideStyle style) {
    vehicles::VehicleController& car = controller_;
    const Vec3 p = body_.position;
    turret(dt, aim);
    at_goal_ = goal.has_value() && flat_length(*goal - p) < arrived;
    if (!goal.has_value() || (at_goal_ && style != RideStyle::Ram)) {
        step(dt, throttle(0.0f), 0.0f, 0);
        return;
    }

    // Backing out of a jam: the wheel the other way, a second of reverse.
    if (reverse_t_ > 0.0f) {
        reverse_t_ -= dt;
        step(dt, -1.0f, reverse_wheel_, 0);
        return;
    }

    float corner_dist = 0.0f;
    float corner_turn = 0.0f;
    float left = 0.0f;
    const Vec3 to = pursuit(*goal, dt, corner_dist, corner_turn, left);
    if (left < arrived && style != RideStyle::Ram) {
        at_goal_ = true;  // a partial path's end: as near as the mesh goes
        step(dt, throttle(0.0f), 0.0f, 0);
        return;
    }

    const float err = wrap(yaw_of(to - p) - car.car_yaw);
    str_ = std::clamp(-err * steer_gain, -1.0f, 1.0f);

    // The way lies behind: back round (a backing car's nose swings the other
    // way) until it lies ahead enough to drive, the rear meets something, the
    // car stalls or back_max passes; then a while forward on full lock before
    // backing again.
    back_wait_ -= dt;
    if (!backing_ && back_wait_ <= 0.0f && std::fabs(err) > back_err &&
        feel(car.car_yaw + pi, feel_min) >= 1.0f) {
        backing_ = true;
        back_t_ = 0.0f;
    }

    if (backing_) {
        back_t_ += dt;
        backed_at_ = clock_;
        const bool stalled = back_t_ > back_stall && car.speed > -stall_speed;
        const bool blocked = feel(car.car_yaw + pi, feel_min) < 1.0f;
        if (std::fabs(err) < drive_err || stalled || blocked ||
            back_t_ > back_max) {
            backing_ = false;
            back_wait_ = back_wait;
        }

        step(dt, -1.0f, err >= 0.0f ? 1.0f : -1.0f, 0);
        progress(dt, err);
        return;
    }

    // The speed cap: the circle that reaches the pursuit point, the next
    // corner, the goal.
    float cap = vehicles::VehicleController::jeep_max_speed;
    const float look = flat_length(to - p);
    const float sin_err = std::fabs(std::sin(err));
    if (sin_err > 1e-3f) {
        cap = std::min(cap, speed_for(look / (2.0f * sin_err)));
    }

    if (std::fabs(err) > pi / 2.0f) {
        cap = std::min(cap, crawl_speed);
    }

    if (corner_turn > sharp_turn) {
        const float corner =
            std::max(crawl_speed,
                     vehicles::VehicleController::jeep_max_speed *
                         (1.0f - corner_turn / pi) * 0.6f);
        cap = std::min(cap, std::sqrt(corner * corner +
                                      2.0f * plan_brake * corner_dist));
    }

    if (style == RideStyle::Arrive) {
        cap = std::min(cap, std::max(crawl_speed,
                                     std::sqrt(2.0f * plan_brake * left)));
    }

    // Feelers: what the mesh does not know (a parked vehicle, a prop it steps
    // over) or a corner cut too close; the car swerves to the freer side and
    // slows to stop short of it.
    const float reach =
        std::clamp(std::fabs(car.speed) * feel_time, feel_min, feel_max);
    const float free = feel(car.car_yaw, reach);
    if (free < 1.0f) {
        const float left_free = feel(car.car_yaw + feeler_angle, reach);
        const float right_free = feel(car.car_yaw - feeler_angle, reach);
        // A positive wheel turns right.
        const float swerve = left_free >= right_free ? -1.0f : 1.0f;
        str_ = std::clamp(str_ + swerve * (1.0f - free) * avoid_gain, -1.0f,
                          1.0f);
        cap = std::min(cap, std::max(crawl_speed,
                                     std::sqrt(2.0f * plan_brake * free *
                                               reach)));
    }

    step(dt, throttle(cap), str_, 0);
    progress(dt, err);
}

float BotRide::feel(float yaw, float reach) const {
    const Vec3 p = body_.position;
    const Vec3 dir = ahead_of(yaw);
    float free = 1.0f;
    const Vec3 centre{p.x, p.y + vehicles::VehicleController::jeep_radius +
                                feel_lift,
                      p.z};
    retroeng::physics::Hit hit;
    if (world_.sweep_sphere(centre,
                            vehicles::VehicleController::jeep_radius,
                            dir * reach, hit) &&
        hit.normal.y < climb_normal_y) {
        free = hit.time;
    }

    // The circles: where the line, widened by the hull, first meets one (one
    // already touched is passed).
    for (const Obstacle& obstacle : obstacles) {
        const float r =
            obstacle.radius + vehicles::VehicleController::jeep_radius;
        const float oc_x = p.x - obstacle.at.x;
        const float oc_z = p.z - obstacle.at.z;
        const float b = oc_x * dir.x + oc_z * dir.z;
        const float c = oc_x * oc_x + oc_z * oc_z - r * r;
        const float disc = b * b - c;
        if (c <= 0.0f || b >= 0.0f || disc < 0.0f) {
            continue;
        }
        free = std::min(free, (-b - std::sqrt(disc)) / reach);
    }

    return free;
}

float BotRide::speed_for(float radius) {
    const float slow = vehicles::VehicleController::jeep_turn_max * radius;
    const float turn_slow = vehicles::VehicleController::jeep_turn_k /
                            vehicles::VehicleController::jeep_turn_max;
    const float v = slow < turn_slow
                        ? slow
                        : std::sqrt(vehicles::VehicleController::jeep_turn_k *
                                    radius);
    return std::max(crawl_speed, v * 0.9f);
}

float BotRide::throttle(float cap) const {
    const float v = controller_.speed;
    if (v < cap - speed_slack_up) {
        return 1.0f;
    }

    return v > cap + speed_slack_down && v > 0.0f ? -1.0f : 0.0f;
}

void BotRide::turret(float dt, const std::optional<Vec3>& aim) {
    vehicles::VehicleController& car = controller_;
    float want_yaw = 0.0f;
    float want_pitch = 0.0f;
    if (aim.has_value()) {
        const Vec3 d = *aim - body_.eye_position();
        want_yaw = wrap(yaw_of(d) - car.car_yaw);
        want_pitch = std::atan2(d.y, flat_length(d)) - car.tilt_pitch();
    }

    const float step_by = turret_rate_ * dt;
    car.aim_yaw =
        wrap(car.aim_yaw + std::clamp(wrap(want_yaw - car.aim_yaw), -step_by,
                                      step_by));
    car.aim_pitch = std::clamp(
        car.aim_pitch + std::clamp(want_pitch - car.aim_pitch, -step_by,
                                   step_by),
        -vehicles::VehicleController::jeep_aim_pitch,
        vehicles::VehicleController::jeep_aim_pitch);
}

Vec3 BotRide::pursuit(const Vec3& goal, float dt, float& corner_dist,
                      float& corner_turn, float& left) {
    const Vec3 p = body_.position;
    plan(goal, dt);
    points_.clear();
    points_.push_back(p);
    for (std::size_t i = static_cast<std::size_t>(corner_);
         i < corners_.size(); ++i) {
        points_.push_back(corners_[i]);
    }
    if (!nav_ || corners_.empty()) {
        points_.push_back(goal);  // no mesh, or none under the car: straight
    }

    corner_dist = points_.size() > 2
                      ? flat_length(points_[1] - p)
                      : std::numeric_limits<float>::max();
    corner_turn = points_.size() > 2
                      ? turn_between(points_[1] - p, points_[2] - points_[1])
                      : 0.0f;
    left = 0.0f;
    for (std::size_t i = 1; i < points_.size(); ++i) {
        left += flat_length(points_[i] - points_[i - 1]);
    }

    // No further than a sharp corner ahead (not across its inside), unless it
    // is near.
    float look =
        std::clamp(std::fabs(controller_.speed) * look_time, look_min, look_max);
    if (corner_turn > sharp_turn) {
        look = std::min(look, std::max(look_min, corner_dist));
    }

    for (std::size_t i = 1; i < points_.size(); ++i) {
        const float leg = flat_length(points_[i] - points_[i - 1]);
        if (leg >= look) {
            const float t = look / std::max(leg, 1.0f);
            return points_[i - 1] + (points_[i] - points_[i - 1]) * t;
        }

        look -= leg;
    }

    return points_.back();
}

void BotRide::plan(const Vec3& goal, float dt) {
    const Vec3 p = body_.position;
    repath_t_ -= dt;
    if (nav_ && (!path_to_.has_value() ||
                 flat_length(*path_to_ - goal) > repath_moved ||
                 repath_t_ <= 0.0f || off_leg(p))) {
        nav_->find_path(p, goal, corners_, nullptr, BotPath::walk_nodes);
        path_to_ = goal;
        corner_ = corners_.empty() ? 0 : 1;  // the first is the start
        repath_t_ = repath_every;
    }

    while (corner_ < static_cast<int>(corners_.size()) &&
           flat_length(corners_[static_cast<std::size_t>(corner_)] - p) <
               corner_reached) {
        ++corner_;
    }
}

bool BotRide::off_leg(const Vec3& p) const {
    if (corner_ == 0 || corner_ >= static_cast<int>(corners_.size())) {
        return false;
    }

    const Vec3& a = corners_[static_cast<std::size_t>(corner_ - 1)];
    const Vec3& b = corners_[static_cast<std::size_t>(corner_)];
    const float ab_x = b.x - a.x;
    const float ab_z = b.z - a.z;
    const float ap_x = p.x - a.x;
    const float ap_z = p.z - a.z;
    const float length_squared = ab_x * ab_x + ab_z * ab_z;
    const float t =
        length_squared > 1.0f
            ? std::clamp((ap_x * ab_x + ap_z * ab_z) / length_squared, 0.0f,
                         1.0f)
            : 0.0f;
    const float miss_x = ap_x - ab_x * t;
    const float miss_z = ap_z - ab_z * t;
    return std::hypot(miss_x, miss_z) > off_path;
}

void BotRide::progress(float dt, float err) {
    const Vec3 p = body_.position;
    check_t_ += dt;
    if (check_t_ < stuck_window) {
        return;
    }

    check_t_ = 0.0f;
    const float moved = flat_length(p - check_at_);
    check_at_ = p;
    // Moving, or a back spell in the window (a turn, not a jam).
    if (moved >= stuck_moved || clock_ - backed_at_ < stuck_window) {
        return;
    }

    // Backing up with the wheel the way that swings the nose to the heading
    // wanted (a backing car turns the other way).
    ++stuck_;
    stuck_at_.push_back(clock_);
    stuck_at_.erase(
        std::remove_if(stuck_at_.begin(), stuck_at_.end(),
                       [this](float at) {
                           return clock_ - at > stuck_long_window;
                       }),
        stuck_at_.end());
    reverse_t_ = reverse_for;
    reverse_wheel_ = err >= 0.0f ? 1.0f : -1.0f;
    repath_t_ = 0.0f;
}

// ----------------------------------------------------------------------- HK

void BotRide::hk(float dt, const std::optional<Vec3>& goal,
                 const std::optional<Vec3>& aim, RideStyle style) {
    const Vec3 p = body_.position;

    // The level speed wanted: at the goal, slowing in to stop on it.
    Vec3 want{0.0f, 0.0f, 0.0f};
    at_goal_ = goal.has_value() && flat_length(*goal - p) < arrived;
    if (goal.has_value() && style != RideStyle::Land) {
        Vec3 to = *goal - p;
        to.y = 0.0f;
        const float d = to.length();
        const float speed = std::min(
            vehicles::VehicleController::hk_speed,
            std::sqrt(2.0f * vehicles::VehicleController::hk_accel * 0.5f * d));
        want = d > 1.0f ? to / d * speed : Vec3{0.0f, 0.0f, 0.0f};
    }

    // The height: over the highest ground under and ahead; climbing over what
    // blocks the way, and going round it at the ceiling.
    const Vec3 heading = want.length_squared() > 1.0f ? want.normalized()
                                                      : ahead_of(body_.yaw);
    float target_y = style == RideStyle::Land ? ground(p)
                                              : ground(p, heading) + cruise;
    const float cap = ceiling_ - vehicles::VehicleController::hk_eye -
                      ceiling_margin;
    if (style != RideStyle::Land && want.length_squared() > 1.0f &&
        blocked(p, want)) {
        target_y = std::max(target_y, p.y + climb_over);
        want *= 0.25f;
        if (cap - p.y < climb_over) {
            want = detour(p, want);
        }
    }

    // Under a low ceiling (no room for cruise) slower: no climbing over what
    // comes.
    if (cap - ground(p, heading) < cruise) {
        want *= low_ceiling_pace;
    }

    target_y = std::min(target_y, cap);
    const float vy = std::clamp((target_y - p.y) * height_gain, -sink_max,
                                rise_max);

    // The nose: at the aim, else along the way; pitched at the aim or along
    // the climb.
    const Vec3 eye = body_.eye_position();
    const float face = aim.has_value()
                           ? yaw_of(*aim - eye)
                       : want.length_squared() > 100.0f ? yaw_of(want)
                                                        : body_.yaw;
    const float pitch =
        aim.has_value()
            ? std::atan2((*aim - eye).y, flat_length(*aim - eye))
            : std::atan2(vy, want.length() + 1.0f);
    const float step_by = turret_rate_ * dt;
    body_.yaw = wrap(body_.yaw + std::clamp(wrap(face - body_.yaw), -step_by,
                                            step_by));
    body_.pitch = std::clamp(pitch,
                             -vehicles::VehicleController::hk_pitch_max,
                             vehicles::VehicleController::hk_pitch_max);

    float fwd = 0.0f;
    float str = 0.0f;
    int vert = 0;
    mix(want, vy, fwd, str, vert);
    const float pace = body_.velocity.length();
    std::uint64_t keys_down = retroeng::TickInput::bit(keys().run);
    if (vert > 0) {
        keys_down |= retroeng::TickInput::bit(keys().jump);
    } else if (vert < 0) {
        keys_down |= retroeng::TickInput::bit(keys().crouch);
    }
    step(dt, fwd, str, keys_down);

    // A touch of the level at speed that was not a landing is a crash.
    const bool touching =
        controller_.on_wall() && style != RideStyle::Land &&
        pace > crash_speed;
    if (touching && !touching_) {
        ++crashes_;
    }

    touching_ = touching;
}

void BotRide::mix(const Vec3& want, float vy, float& fwd, float& str,
                  int& vert) const {
    const Vec3 look = player::PlayerController::direction(body_.yaw,
                                                          body_.pitch);
    const Vec3 ahead = ahead_of(body_.yaw);
    const Vec3 right{std::cos(body_.yaw), 0.0f, -std::sin(body_.yaw)};
    const float cos_y = std::max(std::hypot(look.x, look.z), 0.1f);
    const float along = retroeng::dot(want, ahead);
    const float thrust = along >= 0.0f
                             ? vehicles::VehicleController::hk_speed
                             : vehicles::VehicleController::hk_back_speed;
    fwd = std::clamp(along / (thrust * cos_y), -1.0f, 1.0f);
    float lift = fwd * thrust * look.y;

    // The height first: thrust that lifts or sinks more than the keys make up
    // is cut.
    if (std::fabs(look.y) > 1e-3f &&
        std::fabs(vy - lift) > vehicles::VehicleController::hk_climb) {
        const float direction = vy - lift > 0.0f ? 1.0f : -1.0f;
        const float room = vy - direction * vehicles::VehicleController::hk_climb;
        fwd = std::clamp(room / (thrust * look.y), std::min(0.0f, fwd),
                         std::max(0.0f, fwd));
        lift = fwd * thrust * look.y;
    }

    str = std::clamp(retroeng::dot(want, right) /
                         vehicles::VehicleController::hk_strafe_run,
                     -1.0f, 1.0f);
    const float need = (vy - lift) / vehicles::VehicleController::hk_climb;
    vert = need > key_deadband ? 1 : (need < -key_deadband ? -1 : 0);
}

float BotRide::ground(const Vec3& p, const Vec3& heading) const {
    float top = std::numeric_limits<float>::lowest();
    for (const float k : ground_ahead) {
        top = std::max(top, ground(p + heading * k));
    }
    return top;
}

float BotRide::ground(const Vec3& p) const {
    const Vec3 from{p.x, p.y + ground_from, p.z};
    retroeng::physics::Hit hit;
    return world_.raycast(from, Vec3{0.0f, -1.0f, 0.0f}, ground_reach, hit)
               ? from.y - hit.time
               : p.y - cruise;
}

bool BotRide::blocked(const Vec3& p, const Vec3& want) const {
    const float r = vehicles::VehicleController::hk_radius;
    const Vec3 dir = want.normalized();
    const float reach = sweep_base + want.length();
    retroeng::physics::Hit hit;
    return world_.sweep_sphere(Vec3{p.x, p.y + r, p.z}, r * sweep_widen,
                               dir * reach, hit);
}

Vec3 BotRide::detour(const Vec3& p, const Vec3& want) const {
    const float speed =
        std::max(want.length(), vehicles::VehicleController::hk_strafe * 0.5f);
    const float yaw = yaw_of(want);
    for (const float off : detours) {
        const Vec3 d = ahead_of(yaw + off) * speed;
        if (!blocked(p, d)) {
            return d;
        }
    }

    return Vec3{0.0f, 0.0f, 0.0f};
}

// ------------------------------------------------------------------- shared

void BotRide::step(float dt, float fwd, float str, std::uint64_t keys_down) {
    retroeng::TickInput tick;
    tick.down = keys_down;
    tick.move_x = str;
    tick.move_y = -fwd;
    body_.step(tick, dt, keys());
}

}  // namespace skynet::net
