// Port of SkyNet.Game/Enemies/Enemy.Improved.cs (ROBOT AI IMPROVED). DOS's
// states, scripts, attacks, weapons and damage stay; only how a robot moves and
// when it fires change:
//   flyers   swept body (never inside the level) + look-ahead: turn or climb
//            round props; hovers keep apart from other hovers
//   walkers  probe ahead (middle and shoulders) -> follow the obstacle round;
//            no progress for 1 s -> back off; keep apart from other robots
//   all      see in a cone, hear shots and blasts, alert states
//            (enemy_alert.cpp): patrol, investigate, search round what it
//            knows; side-step when DOS would walk in place next to him; fire
//            only along a clear line
// CLASSIC never reaches this code, so its runs stay DOS's.

#include "gameplay/enemies/enemy.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "retroeng/core/sim_random.h"
#include "world/collision/finite_push.h"

namespace skynet::enemies {
namespace {

constexpr float tau = 6.28318530717958647692f;
constexpr float pi = 3.14159265358979323846f;

float wrap(float a) {
    a = std::fmod(a, tau);
    if (a > pi) a -= tau;
    if (a < -pi) a += tau;
    return a;
}

float approach(float cur, float target, float step) {
    const float d = wrap(target - cur);
    return std::fabs(d) <= step ? target : cur + (d < 0.0f ? -step : step);
}

// ---- the constants of Enemy.Improved.cs ----------------------------------

/// A spot is reached within this (flat units).
constexpr float arrive = 60.0f;
/// Following an obstacle: headings are probed this far ahead; it is given up
/// after this long (s).
constexpr float follow_probe = 80.0f;
constexpr float follow_max = 8.0f;
/// The obstacle is left once the goal's way is clear this far ahead and the
/// goal is no more than leave_slack further than where the obstacle was met.
constexpr float leave_probe = 400.0f;
constexpr float leave_slack = 150.0f;
/// A face steeper than this (|normal Y| below) met at knee height is a wall.
constexpr float wall_normal_y = 0.7f;
/// The drop probe's reach ahead: DOS's, and the least on a nav path.
constexpr float drop_look = 120.0f;
constexpr float drop_look_min = 40.0f;
/// The headings tried while following, from the last one (degrees; negative:
/// toward the obstacle, positive: away from it).
constexpr float follow_angles[] = {-60.0f, -30.0f, 0.0f,  30.0f,
                                   60.0f,  90.0f,  120.0f, 150.0f};
/// Stuck: trying to move, facing its way, for this long with less than this
/// share of its speed covered; it then backs off for back_off_time.
constexpr float stuck_time = 1.0f;
constexpr float stuck_share = 0.2f;
constexpr float back_off_time = 1.5f;
constexpr float stuck_long = 3.0f;
/// Facing within this of where it wants to go counts as trying (radians).
constexpr float facing_slack = 0.35f;
/// The side-step: within near x this of the soldier, step to near x
/// side_step_out from him, this far round (radians).
constexpr float side_step_near = 1.2f;
constexpr float side_step_out = 2.5f;
constexpr float side_step_arc = 1.05f;
/// A flyer looks ahead this many seconds of flight, within these bounds.
constexpr float fly_look_seconds = 0.8f;
constexpr float fly_look_min = 150.0f;
/// An avoidance is kept this long (s); the turn is this much faster meanwhile.
constexpr float avoid_time = 0.8f;
constexpr float avoid_turn_boost = 1.5f;
/// The flyer's headings tried, either side (degrees); 0 is the climb.
constexpr float avoid_angles[] = {35.0f, 0.0f, 70.0f, 110.0f, 150.0f};
/// A homing mine's: the climb first.
constexpr float mine_avoid_angles[] = {0.0f, 35.0f, 70.0f, 110.0f, 150.0f};
/// A climb lower than this is not tried (units).
constexpr float min_rise = 8.0f;
/// A drone without a token holds within this of him (units), and within this
/// share of its weapon's range.
constexpr float hover_hold = 600.0f;
constexpr float hover_hold_share = 0.8f;
/// A drone dodges up this far over its attack height (units).
constexpr float hover_dodge = 100.0f;
/// A tank keeps at least this far from him (units).
constexpr float tank_keep = 600.0f;
/// A climb goes this many body heights up.
constexpr float climb_heights = 1.5f;
/// The flyer's hull: sphere radius bounds, the gap kept from surfaces.
constexpr float hull_min = 8.0f;
constexpr float hull_max = 150.0f;
constexpr float skin = 2.0f;
constexpr int slide_iterations = 3;
constexpr int depenetrate_rounds = 4;
/// Re-aim the hull's spheres once the yaw moved this much (radians).
constexpr float hull_yaw_step = 0.05f;
/// Following re-probes its heading and the way out every this many ticks
/// (11 rays per heading tried); the heading is kept between.
constexpr int follow_every = 4;
/// A clear step probe holds for this many more ticks while the walker has
/// moved less than clear_slack of the probe's 40-unit margin and turned less
/// than acos(clear_cos) (a raptor at 74 u/s: one probe per 4 ticks, 5 u).
constexpr int clear_reuse = 3;
constexpr float clear_slack = 20.0f;
constexpr float clear_cos = 0.999f;
/// Kept beyond the hovers' touch, so the chase drawing them in does not close
/// the gap (units).
constexpr float fly_slack = 8.0f;

}  // namespace

retroeng::Vec3 Enemy::flat(const retroeng::Vec3& v) {
    return {v.x, 0.0f, v.z};
}

retroeng::Vec3 Enemy::heading(float yaw) {
    return {-std::sin(yaw), 0.0f, -std::cos(yaw)};
}

float Enemy::yaw_of(const retroeng::Vec3& flat_to) {
    return std::atan2(-flat_to.x, -flat_to.z);
}

float Enemy::rad(float degrees) { return degrees * pi / 180.0f; }

float Enemy::spacing() const {
    return std::max(std::max(half_size_.x, half_size_.z), 20.0f);
}

// ------------------------------------------------------------------ memory

RobotMemory Enemy::save_memory() const {
    RobotMemory m;
    m.last_seen = last_seen_;
    m.memory_t = memory_t_;
    m.searching = searching_;
    m.search_spot = search_spot_;
    m.search_t = search_t_;
    m.wander_target = wander_target_;
    m.wander_t = wander_t_;
    m.back_off_t = back_off_t_;
    m.back_off_yaw = back_off_yaw_;
    m.rng = improved_rng_.state();
    m.alert = alert_state_;
    m.alert_t = alert_t_;
    m.post = post_;
    m.spot = spot_;
    m.combat = save_combat();
    RobotSearch search;
    search.seen_at = seen_at_;
    search.seen_vel = seen_vel_;
    search.way = search_dir_;
    search.lead = lead_;
    search.slot = slot_;
    search.lead_t = lead_t_;
    m.search = search;
    return m;
}

void Enemy::load_memory(const std::optional<RobotMemory>& memory) {
    RobotMemory none;
    none.rng = improved_rng_.state();
    const RobotMemory& m = memory ? *memory : none;
    last_seen_ = m.last_seen;
    memory_t_ = m.memory_t;
    searching_ = m.searching;
    search_spot_ = m.search_spot;
    search_t_ = m.search_t;
    wander_target_ = m.wander_target;
    wander_t_ = m.wander_t;
    back_off_t_ = m.back_off_t;
    back_off_yaw_ = m.back_off_yaw;
    improved_rng_.set_state(m.rng);
    alert_state_ = m.alert;
    alert_t_ = m.alert_t;
    post_ = m.post.value_or(post_);
    spot_ = m.spot;
    load_combat(m.combat);
    load_search(m.search);
    pausing_ = false;

    // Not saved: a held robot holds where it stands, a search looks round
    // again from here.
    hold_at_ = position_;
    face_.reset();
    look_base_ = yaw_;
    looks_ = 0;
    if (!memory && perceived_) {
        // An older save: a robot that saw him was fighting.
        alert_state_ = RobotAlert::Combat;
    }
}

retroeng::Vec3 Enemy::side_step(const retroeng::Vec3& player, float near) {
    if (side_step_ && flat(*side_step_ - position_).length() > arrive) {
        return *side_step_;
    }

    const retroeng::Vec3 from = flat(position_ - player);
    const float a =
        yaw_of(from.length_squared() > 1.0f ? from : forward()) +
        side_step_side_ * side_step_arc;
    side_step_side_ = -side_step_side_;
    side_step_ = player + heading(a) * std::max(near * side_step_out, 200.0f);
    return *side_step_;
}

// ------------------------------------------------------------------ the move

void Enemy::move_improved(float dt, const AisSenses& senses,
                          const retroeng::Vec3& player) {
    const bool see = senses.see;
    float speed = move_speed_;
    if (state() == 13 && brain_ != nullptr) {
        speed = static_cast<float>(
            brain_->var(48, type_ != nullptr && type_->speed ? *type_->speed
                                                             : 0));
    } else if (state() == 9 && brain_ != nullptr) {
        speed = static_cast<float>(brain_->var(
            56, type_ != nullptr && type_->forward_speed
                    ? *type_->forward_speed
                    : 400));
    }

    // The walker moves while its script plays a walk cycle, as in DOS.
    bool moving = true;
    if (state() == 7 && brain_ != nullptr) {
        moving = (brain_->looping() ||
                  (brain_->one_shot_walker() && brain_->firing_pose() &&
                   (brain_->anim_flags() & AisBrain::anim_done) == 0)) &&
                 !brain_->freeze_anim();
    }

    const bool flyer = state() == 9 || is_flying_;
    const float near = type_ != nullptr && type_->near
                           ? static_cast<float>(*type_->near)
                           : 100.0f;
    retroeng::Vec3 target = see ? player : goal(dt);
    bool side = false;
    if (see && !flyer && state() != 13 && moving &&
        flat(player - position_).length() <= near * side_step_near) {
        target = side_step(player, near);
        side = true;
    } else if (!see || flat(player - position_).length() > near * side_step_out) {
        side_step_.reset();
    }

    // Hurt: to cover. Without a token: a walker flanks him at range, a
    // drone holds off.
    const bool holds_off = !cover_ && waits(sight_of(see));
    if (cover_) {
        target = *cover_;
        side = true;
    } else if (holds_off && state() == 7 && moving) {
        target = flank(player, near);
        side = true;
    } else {
        flank_.reset();
    }

    retroeng::Vec3 to = flat(target - position_);
    const float dist = to.length();

    // A walker on its nav path heads for the next corner; the stop stays the
    // goal's distance.
    float clear = leave_probe;
    drop_look_ = drop_look;
    NavStep step = NavStep::Straight;
    retroeng::Vec3 corner = target;
    float left = dist;
    if (!flyer) {
        step = steer(target, dt, corner, left);
    }

    // The soldier seen in weapon range where the mesh has no way to him: no
    // path, no walking round; it turns to him so the script reaches its fire
    // pose (picked by his bearing, #23).
    const bool cut_off =
        step == NavStep::Hold ||
        (step == NavStep::Corner &&
         nav_result_ == navigation::PathResult::Partial);
    const formats::AisFire* gun = root_->fire();
    const WalkMode mode = see && !side && state() == 7 && cut_off &&
                                  gun != nullptr &&
                                  dist <= static_cast<float>(gun->range)
                              ? WalkMode::Engage
                              : WalkMode::Route;
    if (mode == WalkMode::Engage) {
        step = NavStep::Straight;
        corner = target;
        left = dist;
    }

    nav_step_ = step;
    if (step == NavStep::Corner) {
        // The mesh vouches for the floor up to the corner: no drop probe past
        // it (a catwalk's turn).
        to = flat(corner - position_);
        clear = std::min(leave_probe, to.length());
        drop_look_ = std::clamp(to.length(), drop_look_min, drop_look);
    }

    float want_yaw = !see && face_ ? *face_
                     : to.length() > 1.0f ? yaw_of(to)
                                          : yaw_;
    if (state() == 13 && brain_ != nullptr && brain_->has_var(44)) {
        want_yaw = static_cast<float>(brain_->var(44, 0)) / 2048.0f * tau;
    }

    if (state() == 13 && see && speed > 0.0f && dist <= std::max(near, tank_keep)) {
        speed = 0.0f;  // a tank keeps its range
    }

    if ((state() == 13 && speed < 0.0f) || state() == 9) {
        moving = true;
    } else if (dist <= (see && !side ? near : arrive * 0.5f) ||
               step == NavStep::Hold) {
        moving = false;
    }

    if (flyer) {
        // A hover holds in place where it pauses or holds (DOS hovers stand
        // off the trail); the HK circles, a mine keeps drifting (it homes
        // once it sees him).
        const float hold_range =
            gun != nullptr
                ? std::min(hover_hold,
                           static_cast<float>(gun->range) * hover_hold_share)
                : hover_hold;
        const bool hold = state() == 6 && !is_kamikaze() &&
                          (!moving || (holds_off && dist <= hold_range));
        fly(dt, want_yaw, hold ? 0.0f : speed, see, player);
        return;
    }

    clear_ = clear;
    walk(dt, want_yaw, left, moving ? speed : 0.0f, mode);
}

// ------------------------------------------------------------------ walkers

void Enemy::walk(float dt, float goal_yaw, float goal_dist, float speed,
                 WalkMode mode) {
    float want_yaw = goal_yaw;
    bool trying = std::fabs(speed) > 0.5f;
    bool wants = trying;
    if (mode == WalkMode::Engage) {
        following_ = false;
        back_off_t_ = 0.0f;
    }

    if (back_off_t_ > 0.0f) {
        back_off_t_ -= dt;
        want_yaw = back_off_yaw_;
    } else if (following_ && trying) {
        follow_t_ += dt;
        const bool probe = --follow_probe_ <= 0;
        const bool leave =
            probe && goal_dist < met_at_ + leave_slack &&
            !ground_blocked(heading(goal_yaw), follow_probe) &&
            !long_blocked(heading(goal_yaw));
        if (leave || follow_t_ > follow_max) {
            following_ = false;
            follow_side_ = leave ? follow_side_ : -follow_side_;
        } else {
            // Hysteresis: a clear heading still being turned to is kept, not
            // re-probed from the half-made turn (that flipped it +-170 degrees
            // per probe, #23).
            const bool turning =
                std::fabs(wrap(follow_yaw_ - yaw_)) > facing_slack;
            if (probe &&
                !(turning &&
                  !ground_blocked(heading(follow_yaw_), follow_probe))) {
                follow_yaw_ = follow_heading();
            }

            if (probe) {
                follow_probe_ = follow_every;
            }

            want_yaw = follow_yaw_;
        }
    }

    yaw_ = wrap(approach(yaw_, want_yaw, turn_rate_ * dt));

    // At a nav path's corner, slow while turning (in place past a right
    // angle): a catwalk's turn is not overshot. Not while following or backing
    // off: those headings are not the corner's.
    if (nav_step_ == NavStep::Corner && trying && !following_ &&
        back_off_t_ <= 0.0f) {
        speed *= std::max(std::cos(wrap(want_yaw - yaw_)), 0.0f);
        trying = std::fabs(speed) > 0.5f;
    }

    blocked_ = false;
    if (trying) {
        const retroeng::Vec3 dir = speed < 0.0f ? -forward() : forward();
        const retroeng::Vec3 step = dir * (std::fabs(speed) * dt);
        if (step_blocked(dir, std::fabs(speed) * dt) ||
            !floor_at(position_ + step)) {
            blocked_ = true;
            if (mode == WalkMode::Engage) {
                // Standing its ground facing him is engaging, not being
                // stuck.
                wants = false;
            } else if (!following_ && back_off_t_ <= 0.0f) {
                following_ = true;
                follow_probe_ = 0;
                follow_t_ = 0.0f;
                met_at_ = goal_dist;
            }
        } else {
            position_ += dir * (std::fabs(speed) * dt);
        }
    }

    keep_apart(dt);
    // Stuck counts the wish to move: a turn slowed to a standstill is checked
    // too.
    progress(dt, wants, std::fabs(wrap(want_yaw - yaw_)) < facing_slack,
             speed);
    snap_to_ground(false);
}

bool Enemy::step_blocked(const retroeng::Vec3& dir, float length) {
    if (clear_ticks_ > 0 && retroeng::dot(dir, clear_dir_) > clear_cos &&
        flat(position_ - clear_from_).length() < clear_slack) {
        --clear_ticks_;
        return robot_ahead(dir, length);
    }

    if (ground_blocked(dir, length)) {
        clear_ticks_ = 0;
        return true;
    }

    clear_ticks_ = clear_reuse;
    clear_dir_ = dir;
    clear_from_ = position_;
    return false;
}

float Enemy::shoulder() const {
    // On a nav path no wider than the mesh's body (it vouches for that much
    // room: a catwalk narrower than the robot).
    if (nav_step_ == NavStep::Corner) {
        if (const navigation::NavAgent* body = nav_body()) {
            return std::min(spacing() * 0.8f, body->radius);
        }
    }
    return spacing() * 0.8f;
}

float Enemy::follow_heading() {
    const int away = follow_side_;
    for (float angle : follow_angles) {
        const float yaw = wrap(yaw_ + away * rad(angle));
        if (!ground_blocked(heading(yaw), follow_probe)) {
            return yaw;
        }
    }

    return wrap(yaw_ + pi);
}

bool Enemy::ground_blocked(const retroeng::Vec3& dir, float length) {
    const retroeng::Vec3 step = dir * length;
    if (path_blocked(step) || too_steep(dir) || drop_ahead(dir)) {
        return true;
    }

    // Shoulders at the eye's height, and all three just over a step's height
    // (a kerb, a knee-high wall), the whole way.
    const retroeng::Vec3 side =
        retroeng::Vec3{-dir.z, 0.0f, dir.x} * shoulder();
    const float knee = position_.y + foot_offset_ +
                       (terminator() ? step_terminator : step_other) + 1.0f;
    // The walker's probes across: both shoulders, then the middle.
    const retroeng::Vec3 shoulders[3] = {side, -side, retroeng::Vec3::zero()};
    for (const retroeng::Vec3& s : shoulders) {
        const retroeng::Vec3 eye =
            position_ + s + retroeng::Vec3{0.0f, 60.0f, 0.0f};
        retroeng::physics::Hit hit;
        if (s != retroeng::Vec3::zero() &&
            cast(eye, eye + dir * (length + 40.0f), hit)) {
            return true;
        }

        // A slope or stair tread met low is ground (too_steep judges it); a
        // steep face is a wall.
        const retroeng::Vec3 low{eye.x, knee, eye.z};
        if (cast(low, low + dir * (length + 40.0f), hit) &&
            std::fabs(hit.normal.y) < wall_normal_y) {
            return true;
        }
    }

    return robot_ahead(dir, length);
}

bool Enemy::long_blocked(const retroeng::Vec3& dir) {
    const retroeng::Vec3 knee{
        position_.x,
        position_.y + foot_offset_ +
            (terminator() ? step_terminator : step_other) + 1.0f,
        position_.z};
    const retroeng::Vec3 eye = position_ + retroeng::Vec3{0.0f, 60.0f, 0.0f};
    retroeng::physics::Hit hit;
    return (cast(knee, knee + dir * clear_, hit) &&
            std::fabs(hit.normal.y) < wall_normal_y) ||
           cast(eye, eye + dir * clear_, hit);
}

bool Enemy::robot_ahead(const retroeng::Vec3& dir, float length) {
    for (const std::unique_ptr<Enemy>& other : ctx_->all()) {
        if (other.get() == this || !other->alive() || other->is_flying() ||
            other->state() == 9) {
            continue;
        }

        const retroeng::Vec3 d = flat(other->position() - position_);
        const float along = retroeng::dot(d, dir);
        const float room = spacing() + other->spacing();
        if (along <= 0.0f || along > room + length) {
            continue;
        }

        if ((d - dir * along).length() < room * 0.8f) {
            return true;
        }
    }

    return false;
}

void Enemy::progress(float dt, bool trying, bool facing, float speed) {
    if (!trying) {
        stuck_t_ = still_t_ = 0.0f;
        stuck_from_ = position_;
        return;
    }

    stuck_t_ += dt;
    if (stuck_t_ < stuck_time) {
        return;
    }

    const float moved = flat(position_ - stuck_from_).length();
    stuck_t_ = 0.0f;
    stuck_from_ = position_;
    if (moved >= std::fabs(speed) * stuck_time * stuck_share) {
        still_t_ = 0.0f;
        return;
    }

    still_t_ += stuck_time;
    if (!facing && still_t_ < stuck_long) {
        return;
    }

    still_t_ = 0.0f;

    retroeng::SimRandom& rng = improved_rng_;
    back_off_yaw_ =
        wrap(yaw_ + pi + (rng.next_single() * 2.0f - 1.0f) * pi * 0.5f);
    back_off_t_ = back_off_time;
    following_ = false;
    follow_side_ = -follow_side_;
    lead_t_ = 0.0f;  // a search spot it cannot reach: it looks round from here
    side_step_.reset();
    nav_to_.reset();  // re-plan from the new spot (C# _pathTo = null)
    ++unstuck_;
}

void Enemy::keep_apart(float dt) {
    if (is_stationary_) {
        return;
    }

    retroeng::Vec3 push = retroeng::Vec3::zero();
    for (const std::unique_ptr<Enemy>& other : ctx_->all()) {
        if (other.get() == this || !other->alive() || other->is_flying() ||
            other->state() == 9) {
            continue;
        }

        const retroeng::Vec3 d = flat(position_ - other->position());
        const float len = d.length();
        const float room = spacing() + other->spacing();
        if (len >= room || len < 1e-3f) {
            continue;
        }

        push += d / len * (room - len) * 0.5f;
    }

    const float size = push.length();
    if (size < 1e-3f) {
        return;
    }

    const retroeng::Vec3 dir = push / size;
    push = dir * std::min(size, std::max(move_speed_, 30.0f) * dt);
    if (!path_blocked(push) && !drop_ahead(dir)) {
        position_ += push;
    }
}

// ------------------------------------------------------------------ flyers

const retroeng::physics::SphereBody& Enemy::hull() {
    if (hull_ && std::fabs(wrap(yaw_ - hull_yaw_)) < hull_yaw_step) {
        return *hull_;
    }

    // The spheres about the body at yaw 0 are laid out once; a turn only
    // re-aims them.
    if (!hull_local_) {
        hull_layout();
    }

    const retroeng::Mat4 turn = retroeng::Mat4::create_rotation_y(yaw_);
    std::vector<retroeng::Vec3> turned = *hull_local_;
    for (retroeng::Vec3& offset : turned) {
        offset = turn.transform_point(offset);
    }

    hull_.emplace(hull_radius_, std::move(turned));
    hull_yaw_ = yaw_;
    ++hull_version_;
    return *hull_;
}

void Enemy::hull_layout() {
    const retroeng::Vec3 h = half_size_;
    const bool long_z = h.z >= h.x;
    const float length_half = long_z ? h.z : h.x;
    const float width_half = long_z ? h.x : h.z;
    const float r = std::clamp(std::max(h.y, width_half * 0.7f), hull_min,
                               hull_max);
    const retroeng::Vec3 along =
        long_z ? retroeng::Vec3::unit_z() : retroeng::Vec3::unit_x();
    const retroeng::Vec3 across =
        long_z ? retroeng::Vec3::unit_x() : retroeng::Vec3::unit_z();
    std::vector<retroeng::Vec3> offsets{bounds_centre_};
    const float reach = length_half - r;
    if (reach > 1.0f) {
        offsets.push_back(bounds_centre_ + along * reach);
        offsets.push_back(bounds_centre_ - along * reach);
        if (reach > r) {
            offsets.push_back(bounds_centre_ + along * reach * 0.5f);
            offsets.push_back(bounds_centre_ - along * reach * 0.5f);
        }
    }

    if (width_half - r > 1.0f) {
        offsets.push_back(bounds_centre_ + across * (width_half - r));
        offsets.push_back(bounds_centre_ - across * (width_half - r));
    }

    hull_local_ = std::move(offsets);
    hull_radius_ = r;
}

bool Enemy::hull_hits(const retroeng::physics::SphereBody& hull,
                      const retroeng::Vec3& from,
                      const retroeng::Vec3& motion) {
    retroeng::physics::Hit hit;
    return motion.length_squared() > 1e-6f &&
           ctx_->world().sweep(hull, from, motion, hit);
}

void Enemy::fly(float dt, float want_yaw, float speed, bool see,
                const retroeng::Vec3& player) {
    // Out of the level: after a re-aim or a touch (the swept move keeps it
    // out otherwise), and on the look tick (a mover).
    hull();
    const bool looks = look_due(sense_count_);
    if (hull_version_ != kept_hull_ || blocked_ || looks) {
        kept_hull_ = hull_version_;
        position_ += collision::finite_push(ctx_->world(), hull(), position_,
                                            skin, depenetrate_rounds);
    }

    // A mine within its hull and blast reach of the soldier closes in: the
    // wall he stands at neither turns it away nor holds its hull off (it
    // circled ~87 u out, short of 65, #23).
    const float near = type_ != nullptr && type_->near
                           ? static_cast<float>(*type_->near)
                           : 40.0f;
    if (homes(see) &&
        flat(player - position_).length() <= hull_radius_ + near + kamikaze_reach) {
        avoid_t_ = 0.0f;
        climb_to_.reset();
        blocked_ = false;
        yaw_ = wrap(approach(yaw_, want_yaw, turn_rate_ * dt));
        position_ += mine_way(see, player - position_) * (speed * dt) +
                     retroeng::Vec3{0.0f, lift(dt, speed, see, player), 0.0f};
        return;
    }

    // Look ahead along the flight (backwards while backing off), every
    // fourth tick as the robot looks (staggered); a clear way keeps the
    // course.
    const float sign = speed < 0.0f ? -1.0f : 1.0f;
    float look = std::max(std::fabs(speed) * fly_look_seconds, fly_look_min);
    if (homes(see)) {
        // A mine looks no further than the soldier: a wall behind him is no
        // obstacle (#23).
        look = std::min(look, flat(player - position_).length());
    }

    if (avoid_t_ > 0.0f) {
        avoid_t_ -= dt;
        want_yaw = avoid_yaw_;
    } else if (looks && std::fabs(speed) > 0.5f &&
               hull_hits(hull(), position_,
                         probe(sight_of(see), player) * (sign * look))) {
        avoid(hull(), want_yaw, sign, look, player);
        want_yaw = avoid_t_ > 0.0f ? avoid_yaw_ : want_yaw;
    }

    if (avoid_t_ <= 0.0f) {
        climb_to_.reset();
    }

    yaw_ = wrap(approach(
        yaw_, want_yaw,
        turn_rate_ * dt * (avoid_t_ > 0.0f ? avoid_turn_boost : 1.0f)));
    const retroeng::Vec3 way = avoid_t_ > 0.0f && !(homes(see) && climb_to_)
                                   ? forward()
                                   : fly_way(sight_of(see), player);
    const retroeng::Vec3 motion =
        way * (speed * dt) +
        retroeng::Vec3{0.0f, lift(dt, speed, see, player), 0.0f} +
        strafe(dt, sight_of(see));
    blocked_ = slide(hull(), motion);
    fly_apart(dt, hull());
}

float Enemy::fly_room() const { return std::max(body_size_ * 0.5f, 20.0f); }

bool Enemy::spreads() {
    return is_flying_ && state() != 9 && !is_kamikaze();
}

void Enemy::fly_apart(float dt, const retroeng::physics::SphereBody& hull) {
    // Two hovers closer than their reaches push this one out sideways, up to
    // its speed, sliding along the level. DOS lets them pass through each
    // other (robots carry 0x20, the hover's slide masks it, 0x13b35e): a
    // group on the soldier's trail stacked into one.
    if (!spreads()) {
        return;
    }

    retroeng::Vec3 push = retroeng::Vec3::zero();
    const std::vector<std::unique_ptr<Enemy>>& all = ctx_->all();
    for (std::size_t i = 0; i < all.size(); ++i) {
        Enemy& other = *all[i];
        if (&other == this || !other.alive() || !other.spreads()) {
            continue;
        }

        const float room = fly_room() + other.fly_room() + fly_slack;
        if (retroeng::distance_squared(centre(), other.centre()) >=
            room * room) {
            continue;
        }

        // On one spot: a heading fixed by the pair's places in the list,
        // opposite for each (no dice).
        retroeng::Vec3 d = flat(centre() - other.centre());
        float len = d.length();
        if (len < 1e-3f) {
            std::size_t me = 0;
            while (all[me].get() != this) {
                ++me;
            }

            const std::size_t lo = std::min(me, i);
            const std::size_t hi = std::max(me, i);
            d = heading(static_cast<float>(lo) * 2.4f +
                        static_cast<float>(hi) * 1.1f) *
                (me < i ? 1.0f : -1.0f);
            len = 0.0f;
        } else {
            d = d / len;
        }

        push += d * (room - len) * 0.5f;
    }

    const float size = push.length();
    if (size < 1e-3f) {
        return;
    }

    slide(hull,
          push / size * std::min(size, std::max(move_speed_, 30.0f) * dt));
}

retroeng::Vec3 Enemy::probe(Sight sight, const retroeng::Vec3& player) {
    return homes(sight == Sight::Seen) || hiding() ? fly_way(sight, player)
                                                   : heading(yaw_);
}

retroeng::Vec3 Enemy::fly_way(Sight sight, const retroeng::Vec3& player) {
    if (!hiding()) {
        return mine_way(sight == Sight::Seen, player - position_);
    }

    // A hover straight to its cover (as DOS flies a hover at its point,
    // 0x137545).
    const retroeng::Vec3 to = flat(*cover_ - position_);
    return to.length_squared() > 1.0f ? retroeng::normalize(to)
                                      : retroeng::Vec3::zero();
}

float Enemy::headroom(float rise) {
    const retroeng::Vec3 up{0.0f, 1.0f, 0.0f};
    constexpr float gap = eye_height + skin;
    retroeng::physics::Hit roof;
    if (cast(position_ + up, position_ + up * (rise + gap), roof)) {
        return roof.point.y - gap - position_.y;
    }
    return rise;
}

// A clear way round what lies ahead: a turn toward the goal's side first, the
// climb over it, then wider turns either side; held for avoid_time. A homing
// mine tries the climb first, along its way: turning off took it away from a
// low prop it could pass over.
void Enemy::avoid(const retroeng::physics::SphereBody& hull, float want_yaw,
                  float sign, float look, const retroeng::Vec3& player) {
    const int first = wrap(want_yaw - yaw_) >= 0.0f ? 1 : -1;
    float rise = std::max(body_height_, 40.0f) * climb_heights;
    const bool mine = homes(sees_);
    const retroeng::Vec3 ahead = probe(sight_of(sees_), player);
    if (mine) {
        // Its eye kept under a ceiling: it would lose him.
        rise = std::min(rise, headroom(rise));
    }

    for (float angle : mine ? mine_avoid_angles : avoid_angles) {
        if (angle == 0.0f) {
            const retroeng::Vec3 up{0.0f, rise, 0.0f};
            if (rise >= min_rise && !hull_hits(hull, position_, up) &&
                !hull_hits(hull, position_ + up, ahead * (sign * look))) {
                avoid_yaw_ = yaw_;
                climb_to_ = position_.y + rise;
                avoid_t_ = avoid_time;
                return;
            }

            continue;
        }

        // The flyer's turns: the goal's side first, then the other.
        const int sides[2] = {first, -first};
        for (int side : sides) {
            const float yaw = wrap(yaw_ + side * rad(angle));
            if (hull_hits(hull, position_, heading(yaw) * (sign * look))) {
                continue;
            }

            avoid_yaw_ = yaw;
            avoid_t_ = avoid_time;
            return;
        }
    }

    // Boxed in: turn about (the swept move still keeps the hull out of the
    // level).
    avoid_yaw_ = wrap(yaw_ + pi);
    avoid_t_ = avoid_time;
}

float Enemy::lift(float dt, float speed, bool see,
                  const retroeng::Vec3& player) {
    if (state() == 9) {
        const float min_alt = std::max(
            static_cast<float>(type_ != nullptr && type_->altitude
                                   ? *type_->altitude
                                   : 384) -
                100.0f,
            flyer_min_alt);
        const float reach = std::max(
            static_cast<float>(type_ != nullptr && type_->avoid_radius
                                   ? *type_->avoid_radius
                                   : 400),
            flyer_lookahead);
        float floor = surface_at(position_);
        // The flyer's floor samples ahead, as shares of its reach.
        for (float f : {0.34f, 0.67f, 1.0f}) {
            floor = std::max(floor,
                             surface_at(position_ + forward() * (reach * f)));
        }

        float want_y = std::max(player.y + 31.0f, floor + min_alt);
        if (climb_to_) {
            want_y = std::max(want_y, *climb_to_);
        }

        const float dy = want_y - position_.y;
        const bool urgent =
            position_.y < floor + min_alt * 0.5f || climb_to_.has_value();
        const float vmax =
            (dy > 0.0f ? flyer_climb_speed * (urgent ? 3.0f : 1.0f)
                       : flyer_sink_speed) *
            dt;
        return std::clamp(dy, -vmax, vmax);
    }

    if (state() == 6 && is_kamikaze() && see) {
        const float dy =
            std::max(player.y + 40.0f,
                     climb_to_.value_or(-std::numeric_limits<float>::infinity())) -
            position_.y;
        return std::clamp(dy, -speed * dt, speed * dt);
    }

    if (state() == 6 && see && !hiding() && !climb_to_) {
        // An armed hover attacks at his height, as at DOS's trail point lifted
        // by its shape (0x1375e6): high over him its aim gate shuts (#82). It
        // dodges up from there every other strafe. Without a token too: it
        // fires on its wait draws there; high up it never did (#91). Over him
        // it stays to claw him: the dodge took it out of reach (#95). Nor does
        // one with its guns on mounts dodge (the hover tank): they cannot dip
        // to him from up there.
        const bool over = flat(player - position_).length() <= radius_;
        const bool mounted = root_->fire() == nullptr;
        const float dodge =
            strafe_ > 0 || over || mounted ? 0.0f : hover_dodge;
        const float want =
            player.y + static_cast<float>(type_->shape_height.value_or(0)) + dodge;
        return std::clamp(want - position_.y, -flyer_sink_speed * dt,
                          flyer_climb_speed * dt);
    }

    const float need = std::max(
        hover_need(),
        (climb_to_ ? *climb_to_ : -std::numeric_limits<float>::infinity()) -
            position_.y);
    return std::clamp(need, -flyer_sink_speed * dt, flyer_climb_speed * dt);
}

bool Enemy::slide(const retroeng::physics::SphereBody& hull,
                  retroeng::Vec3 motion) {
    bool met = false;
    for (int i = 0; i < slide_iterations; ++i) {
        const float len = motion.length();
        if (len < 1e-4f) {
            break;
        }

        retroeng::physics::Hit hit;
        if (!ctx_->world().sweep(hull, position_, motion, hit)) {
            position_ += motion;
            break;
        }

        met = true;
        const retroeng::Vec3 dir = motion / len;
        const float travel = std::max(hit.time * len - skin, 0.0f);
        position_ += dir * travel;
        const retroeng::Vec3 rest = motion - dir * travel;
        motion = rest - hit.normal * retroeng::dot(rest, hit.normal);
    }

    return met;
}

// ------------------------------------------------------------------ fire

// A hover tank fires its missiles point blank in DOS and dies of them, as do
// the robots round him (150 hit points, a blast of 250): its laser goes on
// alone there.
bool Enemy::hurts_robots(const formats::AisFire& fire,
                         const retroeng::Vec3& aim) const {
    const float strength = ctx_->blast_strength(fire.ammo);
    const bool choice = std::any_of(
        segments_.begin(), segments_.end(), [this](const EnemyPart* p) {
            return !p->gone && p->fire() != nullptr &&
                   ctx_->blast_strength(p->fire()->ammo) <= 0.0f;
        });
    if (strength <= 0.0f || !choice) {
        return false;
    }

    // Each may close in while the shot flies.
    const float speed = std::max(std::fabs(static_cast<float>(fire.speed)), 1.0f);
    const float flight = retroeng::distance(centre(), aim) / speed;
    const float reach = Blast::reach(strength) + Blast::step_back;
    const auto& all = ctx_->all();
    return std::any_of(
        all.begin(), all.end(), [&aim, flight, reach](const auto& robot) {
            return robot->alive() &&
                   retroeng::distance(robot->centre(), aim) <=
                       reach + robot->body_size_ * 0.5f +
                           robot->move_speed_ * flight;
        });
}

bool Enemy::clear_shot(const EnemyPart& part, const retroeng::Vec3& start,
                       const retroeng::Vec3& aim,
                       const retroeng::Vec3& player) {
    // A gun on a tower sees over what hides the tower's foot from him.
    const bool own = &part != root_.get();
    if (part.is_turret() &&
        !(own ? gun_sight(part, player) : line_of_sight(player))) {
        return false;
    }

    retroeng::physics::Hit hit;
    return !cast(start, aim, hit);
}

}  // namespace skynet::enemies
