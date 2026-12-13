// Port of SkyNet.Game/Enemies/Enemy.Alert.cs: ROBOT AI IMPROVED's perception
// and alert states. Only where a robot goes and faces; DOS's script still
// plays the animations and picks the firing pose.
//
//   Idle --heard / alerted--> Suspicious --1 s--> Investigate --arrived-->
//     Search --28 s--> Return --> Idle
//   any state --sees him--> Combat --lost him--> Search (his last known spot)
//   saw a robot hit, his shot struck near --> Investigate (where he shot
//     from, no hold)
//   Search: his last known spot -> on along his way (400 u) -> two leads
//     beyond (300 u, +-60 deg), a look round at each; searchers of one spot
//     turn off his way by their order (0, +40, -40 deg)
//
// It sees in a cone (cone_walker, cone_flyer; an orb all round) unless in
// combat; a hit still counts as seen (DOS's alert bit). It hears shots and
// blasts (Robots::noise), not steps. Entering combat alerts the robots round
// it (alarm_radius): they investigate its spot.

#include "gameplay/enemies/enemy.h"

#include <algorithm>
#include <cmath>

#include "retroeng/core/sim_random.h"
#include "gameplay/enemies/robot_nav.h"
#include "world/navigation/nav_query.h"

namespace skynet::enemies {
namespace {

constexpr float tau = 6.28318530717958647692f;
constexpr float pi = 3.14159265358979323846f;

float wrap(float a) {
    a = std::fmod(a, tau);
    if (a > pi) {
        a -= tau;
    }
    if (a < -pi) {
        a += tau;
    }
    return a;
}

/// The view cones, full width (degrees): walkers and tanks; hovers and HKs
/// see wider; a flying mine (an orb) all round.
constexpr float cone_walker = 120.0f;
constexpr float cone_flyer = 200.0f;
/// Suspicious: held this long facing the noise (s).
constexpr float suspicious_time = 1.0f;
/// Investigate and Return give up after this long (s): a spot it cannot
/// reach.
constexpr float walk_max = 20.0f;
/// Search: how long it looks before giving up (s), and round what radius
/// once its leads are done (units).
constexpr float search_time = 28.0f;
constexpr float search_radius = 250.0f;
/// The leads after his last known spot: on along his way, then beyond it
/// turned either side (degrees); one shorter than min_lead is turned
/// (lead_turns) (units).
constexpr float ahead_reach = 400.0f;
constexpr float beyond_reach = 300.0f;
constexpr float beyond_turn = 60.0f;
constexpr float min_lead = 100.0f;
/// Leads taken before it looks round at random: the way on and two beyond.
constexpr int search_leads = 3;
/// A lead not reached in this long is looked round from where it got (s).
constexpr float lead_max = 8.0f;
/// Searchers of one spot (within split_radius) turn off his way by their
/// order (degrees).
constexpr float slot_turns[] = {0.0f, 40.0f, -40.0f};
constexpr int slot_turn_count = 3;
constexpr float split_radius = 600.0f;
constexpr int max_slot = 7;
/// A walker's lead: snapped to the mesh within this across and up or down,
/// its path at most this many times its reach.
constexpr float lead_snap = 100.0f;
constexpr float lead_up = 150.0f;
constexpr float lead_detour = 1.8f;
/// A lead blocked straight on tries these turns (degrees).
constexpr float lead_turns[] = {0.0f, 45.0f, -45.0f, 90.0f, -90.0f};
/// A saved way this near unit length (or zero) is kept as it is.
constexpr float unit_slack = 1e-4f;
/// He moves: faster than this (u/s; Enemy.Combat's min_move).
constexpr float min_move = 40.0f;
/// A loaded target speed is held to this (u/s).
constexpr float max_target_speed = 4000.0f;
/// A cover spot is kept this far back from a wall (units).
constexpr float cover_edge = 30.0f;
/// A T-800 searches this many times longer: relentless.
constexpr float terminator_search = 2.0f;
/// A look round: each heading (from the arrival's yaw, degrees) held this
/// long (s).
constexpr float look_turns[] = {90.0f, -90.0f, 180.0f};
constexpr int look_count = 3;
constexpr float look_hold = 1.2f;
/// Patrol: legs up to this far from the post (units), pauses 2-5 s, a look up
/// to this far round (degrees), a leg given up after this long (s).
constexpr float patrol_radius = 300.0f;
constexpr float pause_min = 2.0f;
constexpr float pause_max = 5.0f;
constexpr float patrol_look = 90.0f;
constexpr float patrol_leg = 8.0f;
/// How long a sighting is remembered (s).
constexpr float memory_time = 20.0f;
/// A spot is reached within this (flat units).
constexpr float arrive = 60.0f;
/// Headings a patrol leg tries for a clear way.
constexpr int roam_tries = 6;
/// C# LongBlocked's default reach (Enemy.Improved's leave probe).
constexpr float leave_probe_reach = 400.0f;

}  // namespace

bool Enemy::roams() const {
    const int s = state();
    return (s == 7 || s == 6 || s == 9 || s == 13) && !is_stationary_;
}

bool Enemy::in_cone(const retroeng::Vec3& p) {
    if (ctx_->ai() != RobotAi::Improved || !roams() ||
        (is_flying_ && is_kamikaze()) || alert_state_ == RobotAlert::Combat) {
        return true;
    }

    const retroeng::Vec3 to = flat(p - position_);
    if (to.length_squared() < 1.0f) {
        return true;
    }

    const float cone = is_flying_ || state() == 9 ? cone_flyer : cone_walker;
    return std::fabs(wrap(yaw_of(to) - yaw_)) <= rad(cone * 0.5f);
}

// A tick's perception into the alert state: a sighting is combat (kept for
// memory_time), losing him on a look is a search there; else a noise on a
// look.
void Enemy::remember(float dt, const AisSenses& senses,
                     const std::optional<retroeng::Vec3>& player) {
    seen_t_ += dt;
    if (senses.see && player) {
        // Where he is, on a look only: what it holds between looks is old news.
        if (look_due(sense_count_)) {
            seen_way(dt, *player);
            last_seen_ = *player;
        } else if (!last_seen_) {
            last_seen_ = *player;
        }

        memory_t_ = memory_time;
        if (alert_state_ != RobotAlert::Combat) {
            alert_state_ = RobotAlert::Combat;
            ctx_->alarm(*this);
        }

        return;
    }

    if (!look_due(sense_count_)) {
        return;
    }

    if (alert_state_ == RobotAlert::Combat) {
        const retroeng::Vec3 spot = last_seen_.value_or(position_);
        const bool moved = seen_vel_.length_squared() > min_move * min_move;
        start_search(spot, moved ? seen_vel_ : spot - position_);
        return;
    }

    retroeng::Vec3 at;
    if (roams() && ctx_->heard(position_, heard_seq_, at)) {
        alarmed(at);
    }
}

void Enemy::alarmed(const retroeng::Vec3& spot) {
    if (alert_state_ == RobotAlert::Combat || !roams()) {
        return;
    }

    // The shot's origin it saw beats a noise or a neighbour's place: a
    // bullet that lands after the shot's noise sets the victim off (combat,
    // alarm) after the witness was told where he shot from.
    if (alert_state_ == RobotAlert::Investigate && witness_spot_) {
        return;
    }

    spot_ = spot;
    if (alert_state_ == RobotAlert::Investigate ||
        alert_state_ == RobotAlert::Search) {
        enter(RobotAlert::Investigate, walk_max);
        return;
    }

    hold_at_ = position_;
    enter(RobotAlert::Suspicious, suspicious_time);
}

void Enemy::witnessed(const retroeng::Vec3& origin) {
    if (ctx_->ai() != RobotAi::Improved || !roams() ||
        alert_state_ == RobotAlert::Combat) {
        return;
    }

    spot_ = origin;
    searching_ = false;
    witness_spot_ = true;
    enter(RobotAlert::Investigate, walk_max);
}

void Enemy::witness_hit() {
    if (ctx_->ai() != RobotAi::Improved || witness_clock_ == ctx_->clock()) {
        return;
    }

    // A blast or a spread striking it again this tick: told once.
    witness_clock_ = ctx_->clock();
    ctx_->witness(*this);
}

bool Enemy::watches(const retroeng::Vec3& p) {
    return in_cone(p) && line_of_sight(p);
}

void Enemy::seen_way(float dt, const retroeng::Vec3& p) {
    const retroeng::Vec3 v =
        alert_state_ == RobotAlert::Combat && dt > 0.0f
            ? flat(p - seen_at_) / std::max(seen_t_, dt)
            : retroeng::Vec3::zero();
    const float speed = v.length();
    seen_vel_ = speed > max_target_speed ? v * (max_target_speed / speed) : v;
    seen_at_ = p;
    seen_t_ = 0.0f;
}

int Enemy::searchers(const retroeng::Vec3& spot) const {
    int n = 0;
    for (const auto& o : ctx_->all()) {
        if (o.get() != this && o->alive() &&
            o->alert_state_ == RobotAlert::Search &&
            flat(o->spot_ - spot).length() <= split_radius) {
            ++n;
        }
    }
    return std::min(n, max_slot);
}

void Enemy::enter(RobotAlert state, float time) {
    alert_state_ = state;
    alert_t_ = time;
}

void Enemy::start_search(const retroeng::Vec3& spot, const retroeng::Vec3& way) {
    witness_spot_ = false;
    spot_ = spot;
    search_spot_ = spot;
    searching_ = false;
    const retroeng::Vec3 w = flat(way);
    search_dir_ = w.length_squared() > 1e-6f ? retroeng::normalize(w) : heading(yaw_);
    lead_ = 0;
    lead_t_ = walk_max;
    slot_ = searchers(spot);
    enter(RobotAlert::Search,
          terminator() ? search_time * terminator_search : search_time);
}

// Where a roaming robot goes while it does not see the soldier, by its alert
// state; face_ set: the yaw to turn to while it stands.
retroeng::Vec3 Enemy::goal(float dt) {
    face_.reset();
    alert_t_ -= dt;
    memory_t_ -= dt;
    if (memory_t_ <= 0.0f) {
        last_seen_.reset();
    }

    switch (alert_state_) {
    case RobotAlert::Suspicious:
        face_spot();
        if (alert_t_ <= 0.0f) {
            enter(RobotAlert::Investigate, walk_max);
        }

        return hold_at_;
    case RobotAlert::Investigate:
        if (flat(spot_ - position_).length() > arrive && alert_t_ > 0.0f) {
            return spot_;
        }

        start_search(spot_, heading(yaw_));
        return search(dt);
    case RobotAlert::Combat:
        // Between looks: on to where he was.
        return last_seen_.value_or(position_);
    case RobotAlert::Search:
        return search(dt);
    case RobotAlert::Return:
        if (flat(post_ - position_).length() > arrive && alert_t_ > 0.0f) {
            return post_;
        }

        enter(RobotAlert::Idle, 0.0f);
        pausing_ = false;
        wander_t_ = 0.0f;
        return patrol(dt);
    default:
        return patrol(dt);
    }
}

void Enemy::face_spot() {
    const retroeng::Vec3 to = flat(spot_ - position_);
    if (to.length_squared() > 1.0f) {
        face_ = yaw_of(to);
    }
}

// Search: to the spot, a look round (look_turns), then the next lead
// (next_lead; never the soldier's live place); out of time, back to the post.
retroeng::Vec3 Enemy::search(float dt) {
    if (alert_t_ <= 0.0f) {
        enter(RobotAlert::Return, walk_max);
        return post_;
    }

    if (!searching_) {
        lead_t_ -= dt;
        if (flat(search_spot_ - position_).length() > arrive && lead_t_ > 0.0f) {
            return search_spot_;
        }

        // Stuck or out of time near where it last looked round: on to the
        // next lead.
        const bool again =
            lead_t_ <= 0.0f && flat(position_ - hold_at_).length() < min_lead;
        searching_ = true;
        looks_ = again ? look_count : 0;
        look_base_ = yaw_;
        search_t_ = look_hold;
        hold_at_ = position_;
    }

    if (looks_ < look_count) {
        face_ = wrap(look_base_ + rad(look_turns[looks_]));
        search_t_ -= dt;
        if (search_t_ <= 0.0f) {
            ++looks_;
            search_t_ = look_hold;
        }

        return hold_at_;
    }

    // Looked round: the next lead (none found this tick: it holds and probes
    // on next tick).
    const std::optional<retroeng::Vec3> next = next_lead();
    if (!next) {
        return hold_at_;
    }

    search_spot_ = *next;
    searching_ = false;
    lead_t_ = lead_max;
    return search_spot_;
}

// The spot after this one: on along his way (turned by its order among the
// searchers), then beyond it turned either side in turn; one lead probed a
// tick (none: it could not get there, the next tick tries the next). With
// the leads done, a spot within search_radius of here.
std::optional<retroeng::Vec3> Enemy::next_lead() {
    if (lead_ < search_leads) {
        ++lead_;
        const float side = slot_ % 2 == 0 ? 1.0f : -1.0f;
        if (lead_ == 1) {
            return lead(spot_, turn(search_dir_, slot_turns[slot_ % slot_turn_count]),
                        ahead_reach, side);
        }
        const float beyond = (lead_ % 2 == 0 ? beyond_turn : -beyond_turn) * side;
        return lead(search_spot_, turn(search_dir_, beyond), beyond_reach, side);
    }

    lead_ = search_leads + 1;
    retroeng::SimRandom& rng = improved_rng_;
    const float a = rng.next_single() * tau;
    return search_spot_ + heading(a) * (search_radius * rng.next_single());
}

// A spot about `reach` from `from` along `dir` it can get to, at least
// min_lead off it and off the robot; else turned (lead_turns); none: none.
std::optional<retroeng::Vec3> Enemy::lead(const retroeng::Vec3& from,
                                          const retroeng::Vec3& dir,
                                          float reach, float side) {
    for (const float t : lead_turns) {
        const std::optional<retroeng::Vec3> spot =
            lead_along(from, turn(dir, t * side), reach);
        if (spot && flat(*spot - from).length() >= min_lead &&
            flat(*spot - position_).length() >= min_lead) {
            return spot;
        }
    }
    return std::nullopt;
}

// Where it gets toward from + dir * reach: a walker on its nav mesh the mesh
// point there with a path no longer than lead_detour x the reach; a flyer the
// whole way if its hull passes at its height; else as far as a ray at eye
// height goes.
std::optional<retroeng::Vec3> Enemy::lead_along(const retroeng::Vec3& from,
                                                const retroeng::Vec3& dir,
                                                float reach) {
    if (is_flying_) {
        const retroeng::Vec3 aloft{from.x, position_.y, from.z};
        if (hull_hits(hull(), aloft, dir * reach)) {
            return std::nullopt;
        }
        return from + dir * reach;
    }

    const navigation::NavAgent* body = nav_body();
    navigation::NavQuery* nav = body != nullptr && ctx_->nav() != nullptr
                                    ? ctx_->nav()->query_for(*body)
                                    : nullptr;
    if (nav != nullptr) {
        return mesh_lead(*nav, from, from + dir * reach, reach);
    }

    const retroeng::Vec3 eye = from + retroeng::Vec3{0.0f, eye_height, 0.0f};
    retroeng::physics::Hit hit;
    if (cast(eye, eye + dir * reach, hit)) {
        return from + dir * (flat(hit.point - eye).length() - cover_edge);
    }
    return from + dir * reach;
}

// The mesh point nearest `want` with a found path from `from` no longer than
// lead_detour x `reach`. The path goes into the robot's own corner list; its
// next step plans afresh.
std::optional<retroeng::Vec3> Enemy::mesh_lead(navigation::NavQuery& nav,
                                               const retroeng::Vec3& from,
                                               const retroeng::Vec3& want,
                                               float reach) {
    retroeng::Vec3 spot;
    if (!nav.nearest(want, retroeng::Vec3{lead_snap, lead_up, lead_snap}, spot)) {
        return std::nullopt;
    }

    const bool found =
        nav.find_path(from, spot, nav_corners_) == navigation::PathResult::Found;
    nav_to_.reset();
    float length = 0.0f;
    for (std::size_t i = 1; i < nav_corners_.size(); ++i) {
        length += retroeng::distance(nav_corners_[i - 1], nav_corners_[i]);
    }

    nav_corners_.clear();
    nav_corner_ = 0;
    if (found && length <= reach * lead_detour) {
        return spot;
    }
    return std::nullopt;
}

retroeng::Vec3 Enemy::turn(const retroeng::Vec3& dir, float degrees) {
    return heading(yaw_of(dir) + rad(degrees));
}

// A saved search put back, held to what the robot reaches itself; none (an
// older save): his way unknown.
void Enemy::load_search(const std::optional<RobotSearch>& search) {
    RobotSearch none;
    none.seen_at = last_seen_.value_or(position_);
    none.lead_t = walk_max;
    const RobotSearch& s = search ? *search : none;
    const float speed = s.seen_vel.length();
    seen_at_ = s.seen_at;
    seen_vel_ = speed > max_target_speed ? s.seen_vel * (max_target_speed / speed)
                                         : s.seen_vel;

    // A unit way (or none: a robot that never searched) is kept as saved, so
    // a save loaded saves the same; any other is a crafted one, made flat and
    // unit.
    const retroeng::Vec3 way = flat(s.way);
    const float len = way.length();
    search_dir_ = std::fabs(len - 1.0f) <= unit_slack || len <= unit_slack
                      ? way
                      : retroeng::normalize(way);
    lead_ = std::clamp(s.lead, 0, search_leads + 1);
    slot_ = std::clamp(s.slot, 0, max_slot);
    lead_t_ = std::clamp(s.lead_t, 0.0f, walk_max);
}

// Idle: a pause (2-5 s, turned to a look round), then a short leg to a spot
// within patrol_radius of the post whose way is clear (#57: DOS robots stand;
// the old wander never stopped).
retroeng::Vec3 Enemy::patrol(float dt) {
    wander_t_ -= dt;
    retroeng::SimRandom& rng = improved_rng_;
    if (pausing_) {
        face_ = look_yaw_;
        if (wander_t_ > 0.0f) {
            return hold_at_;
        }

        pausing_ = false;
        wander_t_ = patrol_leg;
        wander_target_ = patrol_spot();
        return wander_target_;
    }

    if (wander_t_ > 0.0f && flat(wander_target_ - position_).length() > arrive &&
        !(blocked_ && !following_)) {
        return wander_target_;
    }

    pausing_ = true;
    wander_t_ = pause_min + (pause_max - pause_min) * rng.next_single();
    look_yaw_ = wrap(yaw_ + rad(patrol_look) * (rng.next_single() * 2.0f - 1.0f));
    hold_at_ = position_;
    face_ = look_yaw_;
    return hold_at_;
}

// A spot round the post: a few headings tried for a clear way from here.
retroeng::Vec3 Enemy::patrol_spot() {
    retroeng::SimRandom& rng = improved_rng_;
    const float a0 = rng.next_single() * tau;
    const float reach = patrol_radius * (0.3f + 0.7f * rng.next_single());
    clear_ = leave_probe_reach;
    for (int i = 0; i < roam_tries; ++i) {
        const retroeng::Vec3 spot =
            post_ + heading(a0 + static_cast<float>(i) * tau / roam_tries) * reach;
        const retroeng::Vec3 to = flat(spot - position_);
        if (to.length_squared() < 1.0f || !long_blocked(retroeng::normalize(to))) {
            return spot;
        }
    }

    return post_;
}

}  // namespace skynet::enemies
