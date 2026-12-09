// Port of SkyNet.Game/Enemies/Enemy.Combat.cs: ROBOT AI IMPROVED's combat,
// robots that shoot as straight as DOS's (the owner's ruling, 2026-12-01: no
// aim error, it made IMPROVED weaker than CLASSIC; DOS's damage, fire roll
// and difficulty stay).
//
//   sees him -> reaction (0.3-0.8 s) -> aim swings onto him at its turn rate
//            -> fires straight at him
//   attack tokens: at most Robots::max_attackers roaming robots fire freely
//   (lowest index first); the rest fire at wait_fire of the rate and flank
//   him at range (T-800s keep coming), drones hold off
//   hurt below cover_hp: small walkers and drones go where he cannot see
//   them, hold, return
//
// No lead on moving targets (it would raise the hit rate).

#include "gameplay/enemies/enemy.h"

#include <algorithm>
#include <cmath>

#include "retroeng/core/sim_random.h"
#include "gameplay/enemies/robot_nav.h"
#include "world/navigation/nav_query.h"

namespace skynet::enemies {
namespace {

constexpr float tau = 6.28318530717958647692f;

/// A kind's flavour: reaction (s), aim turn (x its turn rate).
struct CombatStyle {
    float reaction;
    float aim_turn;
};

/// By Enemy::CombatKind: T-800s slow to start and to swing, drones quick.
constexpr CombatStyle styles[] = {
    {0.5f, 1.0f},  // walker
    {0.8f, 0.7f},  // terminator
    {0.3f, 1.0f},  // hover
    {0.4f, 1.0f},  // hk
    {0.6f, 0.8f},  // tank
    {0.5f, 1.0f},  // turret
};

/// The soldier's eye over his feet (DOS 0xd49b4).
constexpr float dos_eye = 75.0f;
/// The reaction varies by this share either way (own stream).
constexpr float react_jitter = 0.25f;
/// Contact lost this long (s) counts as lost: the next sighting is a new
/// acquire.
constexpr float reacquire_grace = 1.0f;
/// Without a token a robot still fires, at this share of DOS's fire roll.
constexpr float wait_fire = 0.6f;
/// The least aim swing (rad/s), and the aim must be this close (cos) to him
/// to fire.
constexpr float aim_turn_min = 1.0f;
constexpr float aim_ready_cos = 0.955f;
/// A token: held for at most this many shots or seconds, then rested.
constexpr int burst_shots = 5;
constexpr float burst_time = 3.0f;
constexpr float token_rest = 1.5f;
/// Flanking without a token: this far round him (radians), within these
/// ranges (units).
constexpr float flank_arc = 0.6f;
constexpr float flank_min = 300.0f;
constexpr float flank_max = 1000.0f;
/// A drone strafes at this share of its speed, flipping every 1-2 s.
constexpr float strafe_share = 0.35f;
constexpr float strafe_min = 1.0f;
constexpr float strafe_var = 1.0f;
/// Hurt below this share of its hit points, a small robot or drone breaks
/// his line of sight.
constexpr float cover_hp = 0.35f;
/// Cover: candidates tried per tick, the time to get there, to hold, and to
/// rest before the next (s).
constexpr int cover_per_tick = 2;
constexpr float cover_max = 6.0f;
constexpr float cover_hold = 3.0f;
constexpr float cover_rest = 10.0f;
/// A cover spot is kept this far back from a mesh edge (units).
constexpr float cover_edge = 30.0f;
/// Cover candidates: these headings from away-from-him (degrees), at these
/// reaches (units).
constexpr float cover_angles[] = {0.0f, 50.0f, -50.0f, 100.0f, -100.0f, 150.0f};
constexpr int cover_angle_count = 6;
constexpr float cover_reach[] = {300.0f, 600.0f};
constexpr int cover_tries = cover_angle_count * 2;
/// A spot is reached within this (flat units).
constexpr float arrive = 60.0f;
/// Side steps stop this many near ranges out (Enemy.Improved's).
constexpr float side_step_out = 2.5f;

retroeng::Vec3 rotate_toward(const retroeng::Vec3& from,
                             const retroeng::Vec3& to, float step) {
    const float angle = std::acos(std::clamp(retroeng::dot(from, to), -1.0f, 1.0f));
    if (angle <= step) {
        return to;
    }

    retroeng::Vec3 axis = retroeng::cross(from, to);
    if (axis.length_squared() < 1e-8f) {
        axis = std::fabs(from.y) < 0.9f
                   ? retroeng::cross(from, retroeng::Vec3{0.0f, 1.0f, 0.0f})
                   : retroeng::cross(from, retroeng::Vec3{1.0f, 0.0f, 0.0f});
    }

    // Rodrigues: from turned by `step` about the unit axis.
    const retroeng::Vec3 k = retroeng::normalize(axis);
    const float c = std::cos(step);
    const float s = std::sin(step);
    const retroeng::Vec3 r = from * c + retroeng::cross(k, from) * s +
                             k * (retroeng::dot(k, from) * (1.0f - c));
    return retroeng::normalize(r);
}

}  // namespace

Enemy::CombatKind Enemy::kind() const {
    switch (state()) {
    case 9:
        return CombatKind::Hk;
    case 13:
        return CombatKind::Tank;
    case 7:
        return terminator() ? CombatKind::Terminator : CombatKind::Walker;
    case 6:
        return is_flying_ ? CombatKind::Hover : CombatKind::Tank;
    default:
        return CombatKind::Turret;
    }
}

float Enemy::reaction() const {
    return styles[static_cast<int>(kind())].reaction;
}

bool Enemy::needs_token() {
    return roams() && !is_kamikaze();
}

bool Enemy::can_cover() {
    if (is_stationary_ || is_kamikaze()) {
        return false;
    }
    return (state() == 7 && !terminator() && spacing() <= small_spacing) ||
           (state() == 6 && is_flying_);
}

bool Enemy::waits(Sight sight) {
    return sight == Sight::Seen && needs_token() && !token_ &&
           kind() != CombatKind::Terminator;
}

bool Enemy::gun_sees() const {
    for (const EnemyPart* seg : turrets_) {
        if (seg != root_.get() && !seg->gone && seg->perceived) {
            return true;
        }
    }
    return false;
}

bool Enemy::watches_shooter(const EnemyPart& segment) const {
    return ctx_->ai() == RobotAi::Improved && &segment != root_.get() &&
           (contact_ || alert_waits());
}

bool Enemy::alert_waits() const {
    return std::any_of(turrets_.begin(), turrets_.end(),
                       [](const EnemyPart* p) { return !p->gone && p->alerted; });
}

bool Enemy::awaits_shooter() const {
    return !roams() && alert_waits();
}

// ------------------------------------------------------------------ the tick

// A tick's combat state against the soldier at `feet`: in contact while the
// robot or one of its guns perceives him.
void Enemy::update_combat(float dt, const AisSenses& senses,
                          const retroeng::Vec3& feet) {
    stale_t_ = 0.0f;
    const bool contact = senses.see || gun_sees();
    if (contact && !contact_) {
        acquire();
    }

    lost_t_ = contact ? 0.0f : lost_t_ + dt;
    if (lost_t_ > reacquire_grace) {
        contact_ = false;
    }

    token_rest_ = std::max(token_rest_ - dt, 0.0f);
    if (token_) {
        token_t_ += dt;
    }

    if (contact_ && dt > 0.0f) {
        track(dt, feet);
    }

    update_cover(dt, feet);
}

// A first sighting (or one after a loss): the reaction starts, the aim points
// where its gun does.
void Enemy::acquire() {
    contact_ = true;
    react_t_ = reaction() *
               (1.0f + react_jitter * (improved_rng_.next_single() * 2.0f - 1.0f));
    const EnemyPart* g = gun();
    aim_dir_ = g != nullptr ? g->forward() : forward();
}

const EnemyPart* Enemy::gun() const {
    for (const EnemyPart* p : segments_) {
        if (p->fire() != nullptr && !p->gone) {
            return p;
        }
    }
    return nullptr;
}

// Tracking: the reaction runs out, the aim swings onto his eye at the type's
// turn rate.
void Enemy::track(float dt, const retroeng::Vec3& feet) {
    react_t_ = std::max(react_t_ - dt, 0.0f);
    const retroeng::Vec3 to = feet + retroeng::Vec3{0.0f, dos_eye, 0.0f} -
                              centre();
    if (to.length_squared() > 1.0f) {
        aim_dir_ = rotate_toward(aim_dir_, retroeng::normalize(to), aim_turn() * dt);
    }
}

// The aim's swing (rad/s): the fastest of the body's and its guns' turn, by
// its kind.
float Enemy::aim_turn() const {
    float rate = turn_rate_;
    for (const EnemyPart* p : turrets_) {
        if (p->type != nullptr && p->type->turn && *p->type->turn > 0) {
            rate = std::max(rate, static_cast<float>(*p->type->turn) / 2048.0f * tau);
        }
    }

    return std::max(rate, aim_turn_min) * styles[static_cast<int>(kind())].aim_turn;
}

// ------------------------------------------------------------------ fire

// May fire at `aim` now: reacted, not hiding, its aim on him; without a token
// it needs, only on a wait_fire draw of its own stream.
bool Enemy::ready(const retroeng::Vec3& aim) {
    if (!contact_ || react_t_ > 0.0f || cover_) {
        return false;
    }

    const retroeng::Vec3 to = aim - centre();
    if (to.length_squared() >= 1.0f &&
        retroeng::dot(aim_dir_, retroeng::normalize(to)) < aim_ready_cos) {
        return false;
    }

    return !needs_token() || token_ || improved_rng_.next_single() < wait_fire;
}

// ------------------------------------------------------ tokens (Robots)

bool Enemy::wants_token() {
    return alive() && needs_token() && contact_ && react_t_ <= 0.0f &&
           token_rest_ <= 0.0f && !cover_ && fresh();
}

bool Enemy::keeps_token() const {
    return alive() && contact_ && !cover_ && fresh();
}

bool Enemy::burst_over() const {
    return token_t_ >= burst_time || token_shots_ >= burst_shots;
}

bool Enemy::fresh() const {
    return stale_t_ <= stale_time;
}

void Enemy::age_combat(float dt) {
    stale_t_ = std::min(stale_t_ + dt, stale_time + 1.0f);
}

void Enemy::seek_cover_now() {
    cover_rest_ = 0.0f;
    cover_try_ = 0;
}

void Enemy::take_token() {
    token_ = true;
    token_t_ = 0.0f;
    token_shots_ = 0;
}

void Enemy::drop_token() {
    token_ = false;
    token_rest_ = token_rest;
}

// ------------------------------------------------------------------ moves

// Flanking without a token: a spot round him at its range, as far as it can
// get (way_to; none: it holds), kept until reached (then the other way).
retroeng::Vec3 Enemy::flank(const retroeng::Vec3& player, float near) {
    if (flank_ && flat(*flank_ - position_).length() > arrive) {
        return *flank_;
    }

    const retroeng::Vec3 from = flat(position_ - player);
    const float reach = std::clamp(from.length(),
                                   std::max(near * side_step_out, flank_min), flank_max);
    const float a = yaw_of(from.length_squared() > 1.0f ? from : forward()) +
                    static_cast<float>(flank_side_) * flank_arc;
    flank_side_ = -flank_side_;
    const retroeng::Vec3 way = flat(player + heading(a) * reach - position_);
    const float len = way.length();
    const retroeng::Vec3 dir = len > arrive ? way / len : retroeng::Vec3::zero();
    flank_ = position_;
    if (len > arrive && !blocked_for(dir, len) && !robot_ahead(dir, len)) {
        flank_ = way_to(dir, len).value_or(position_);
    }
    return *flank_;
}

// A drone's sideways drift while it fights (flips every 1-2 s or when it
// meets something).
retroeng::Vec3 Enemy::strafe(float dt, Sight sight) {
    if (ctx_->ai() != RobotAi::Improved || kind() != CombatKind::Hover ||
        is_kamikaze() || sight != Sight::Seen || cover_) {
        return retroeng::Vec3::zero();
    }

    strafe_t_ -= dt;
    if (strafe_t_ <= 0.0f || blocked_) {
        strafe_ = -strafe_;
        strafe_t_ = strafe_min + strafe_var * improved_rng_.next_single();
    }

    const retroeng::Vec3 right{std::cos(yaw_), 0.0f, -std::sin(yaw_)};
    return right * (static_cast<float>(strafe_) * move_speed_ * strafe_share * dt);
}

// ------------------------------------------------------------------ cover

// Cover: hurt and fighting, it looks for a spot he cannot see (a few
// candidates a tick); there (or out of his sight) it holds, then fights on
// and rests before the next.
void Enemy::update_cover(float dt, const retroeng::Vec3& feet) {
    if (cover_) {
        cover_t_ -= dt;
        if (!cover_held_ && (flat(*cover_ - position_).length() <= arrive || !sees_)) {
            cover_held_ = true;
            cover_t_ = cover_hold;
        }

        if (cover_t_ <= 0.0f) {
            cover_.reset();
            cover_held_ = false;
            cover_rest_ = cover_rest;
        }
        return;
    }

    if (cover_rest_ > 0.0f) {
        cover_rest_ -= dt;
        return;
    }

    if (!can_cover() || !contact_ || hp() >= max_hp_ * cover_hp) {
        cover_try_ = 0;
        return;
    }

    for (int n = 0; n < cover_per_tick && cover_try_ < cover_tries; ++n, ++cover_try_) {
        if (const std::optional<retroeng::Vec3> found = cover_at(cover_try_, feet)) {
            cover_ = found;
            cover_t_ = cover_max;
            cover_held_ = false;
            cover_try_ = 0;
            return;
        }
    }

    if (cover_try_ >= cover_tries) {
        // None round here: fight on.
        cover_try_ = 0;
        cover_rest_ = cover_rest;
    }
}

// Candidate `i`: a spot away from him it can get to, with level between his
// eye and its own there; none: not one.
std::optional<retroeng::Vec3> Enemy::cover_at(int i, const retroeng::Vec3& feet) {
    const retroeng::Vec3 away = flat(position_ - feet);
    const float a = yaw_of(away.length_squared() > 1.0f ? away : -forward()) +
                    rad(cover_angles[i % cover_angle_count]);
    const retroeng::Vec3 dir = heading(a);
    const float reach = cover_reach[i / cover_angle_count];
    const std::optional<retroeng::Vec3> spot = way_to(dir, reach);
    if (!spot) {
        return std::nullopt;
    }

    const retroeng::Vec3 eye = feet + retroeng::Vec3{0.0f, dos_eye, 0.0f};
    retroeng::physics::Hit hit;
    if (!cast(eye, *spot + retroeng::Vec3{0.0f, eye_height, 0.0f}, hit)) {
        return std::nullopt;
    }
    return spot;
}

// How far along `dir` it gets, up to `reach`: a flyer's hull sweep, a
// walker's nav mesh (or its probes without one).
std::optional<retroeng::Vec3> Enemy::way_to(const retroeng::Vec3& dir, float reach) {
    const retroeng::Vec3 spot = position_ + dir * reach;
    if (is_flying_) {
        if (hull_hits(hull(), position_, spot - position_)) {
            return std::nullopt;
        }
        return spot;
    }

    const navigation::NavAgent* body = nav_body();
    navigation::NavQuery* nav =
        body != nullptr && ctx_->nav() != nullptr ? ctx_->nav()->query_for(*body) : nullptr;
    if (nav == nullptr) {
        if (blocked_for(dir, reach) || drop_ahead(dir)) {
            return std::nullopt;
        }
        return spot;
    }

    const retroeng::Vec3 foot{0.0f, foot_offset_, 0.0f};
    retroeng::Vec3 hit;
    if (!nav->raycast(position_ + foot, spot + foot, hit)) {
        return spot;
    }

    const float got = flat(hit - position_).length() - cover_edge;
    if (got < arrive) {
        return std::nullopt;
    }
    return position_ + dir * got;
}

bool Enemy::blocked_for(const retroeng::Vec3& dir, float reach) {
    const float kept = clear_;
    clear_ = reach;
    const bool blocked = long_blocked(dir);
    clear_ = kept;
    return blocked;
}

// ------------------------------------------------------------------ memory

RobotCombat Enemy::save_combat() const {
    RobotCombat c;
    c.contact = contact_;
    c.lost_t = lost_t_;
    c.react_t = react_t_;
    c.aim_dir = aim_dir_;
    c.token = token_;
    c.token_t = token_t_;
    c.token_shots = token_shots_;
    c.token_rest = token_rest_;
    c.cover = cover_;
    c.cover_t = cover_t_;
    c.cover_held = cover_held_;
    c.cover_rest = cover_rest_;
    c.cover_try = cover_try_;
    c.strafe = strafe_;
    c.strafe_t = strafe_t_;
    c.flank = flank_;
    c.flank_side = flank_side_;
    c.stale_t = stale_t_;
    return c;
}

// A saved fight put back, its numbers held to their ranges; none (an older
// save): no contact. Each number held to what the robot can reach itself: a
// crafted save must not silence it.
void Enemy::load_combat(const std::optional<RobotCombat>& combat) {
    RobotCombat none;
    none.aim_dir = forward();
    none.stale_t = stale_time + 1.0f;
    const RobotCombat& c = combat ? *combat : none;
    const float react = reaction() * (1.0f + react_jitter);
    contact_ = c.contact;
    lost_t_ = c.lost_t;
    react_t_ = std::clamp(c.react_t, 0.0f, react);
    aim_dir_ = c.aim_dir.length_squared() > 1e-6f ? retroeng::normalize(c.aim_dir)
                                                 : forward();
    token_ = c.token;
    token_t_ = std::clamp(c.token_t, 0.0f, burst_time);
    token_shots_ = std::clamp(c.token_shots, 0, burst_shots);
    token_rest_ = std::clamp(c.token_rest, 0.0f, token_rest);
    cover_ = can_cover() ? c.cover : std::nullopt;
    cover_t_ = std::clamp(c.cover_t, 0.0f, std::max(cover_max, cover_hold));
    cover_held_ = c.cover_held;
    cover_rest_ = std::clamp(c.cover_rest, 0.0f, cover_rest);
    cover_try_ = std::clamp(c.cover_try, 0, cover_tries);
    strafe_ = c.strafe < 0 ? -1 : 1;
    strafe_t_ = std::clamp(c.strafe_t, 0.0f, strafe_min + strafe_var);
    flank_ = c.flank;
    flank_side_ = c.flank_side < 0 ? -1 : 1;
    stale_t_ = std::clamp(c.stale_t, 0.0f, stale_time + 1.0f);
}

}  // namespace skynet::enemies
