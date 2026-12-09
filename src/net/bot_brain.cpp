#include "net/bot_brain.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "net/bot_arms.h"
#include "net/bot_math.h"

namespace skynet::net {

namespace {

using bot_math::flat;

/// Think ticks are spread over this many 60 Hz ticks (think_interval): bot n
/// thinks on tick (n x phase_stride) mod it, so a dozen never think on one
/// tick.
constexpr int think_ticks = 12;
constexpr int phase_stride = 5;

// ---- nodes ----

/// Retreat below a health share of retreat_low (reckless) to retreat_high
/// (careful); outgunned by weak_gap ranks below weak_low to weak_high; back
/// once over the recover share or after retreat_max s.
constexpr float retreat_low = 0.15f;
constexpr float retreat_high = 0.45f;
constexpr float weak_low = 0.3f;
constexpr float weak_high = 0.9f;
constexpr float retreat_max = 12.0f;
constexpr int weak_gap = 4;

/// The bot walks to this far off the vehicle's middle, on its side.
constexpr float board_side = 85.0f;

// ---- vehicles ----
//
//   on foot ─ a goal (pick_goal): a free whole vehicle under open sky,
//   │         unclaimed, its value over the walk ─► claim, walk to its side ─►
//   │         enter_vehicle (decide: gone, enemy close, overdue ─► drop)
//   driving ─ BotDriver: jeep path / HK flight to the orbit point, the last
//   │         seen place or a roam goal
//   └ decide: hull low, stuck for long, target where the vehicle cannot go
//     ─► out (an HK lands first)
//     a wreck: the server puts it out ─► on foot

}  // namespace

BotBrain::BotBrain(int id, int skill,
                   retroeng::physics::CollisionWorld& world,
                   const weapons::WeaponTable& table, std::mt19937& rng,
                   std::shared_ptr<const navigation::NavMesh> nav,
                   const BotRides& rides, const BotTraits& traits,
                   BotClaims* claims)
    : self_(id, skill, world, table, rng, traits),
      senses_(self_),
      path_(self_, std::move(nav)),
      // Its own claims when no server's bots share theirs.
      goals_(self_, path_, claims != nullptr ? *claims : own_claims_),
      legs_(self_),
      driver_(self_, rides),
      shots_(self_),
      gun_(self_, shots_) {
    // The think tick in the rotation, from the id (bots count down from -1).
    phase_ = static_cast<int>(
        static_cast<std::uint32_t>((DmServer::first_bot_id - id) *
                                   phase_stride) %
        static_cast<std::uint32_t>(think_ticks));
    pick_weapon();
}

void BotBrain::pick_weapon() {
    hold(BotArms::choices[static_cast<std::size_t>(
        self_.dice.below(static_cast<int>(BotArms::choices.size())))]);
}

void BotBrain::spawn(const Vec3& feet, float yaw) {
    driver_.spawn();
    goals_.spawn();
    self_.body.spawn(feet, yaw);
    senses_.spawn();
    path_.forget();
    gun_.spawn();
    legs_.spawn();
    state_ = BotState::SeekItem;
    retreat_t_ = 0.0f;
    pick_weapon();
}

bool BotBrain::took(int sprite) {
    const std::optional<int> taken =
        BotArms::taken(sprite, self_.weapon, self_.table);
    if (!taken.has_value()) {
        return false;
    }

    hold(*taken);
    weapons_taken_++;
    return true;
}

void BotBrain::took(const DmPickup& item, double now) {
    goals_.avoids().set_item(item.key, now + DmProtocol::pickup_respawn);
    took(item.sprite);
}

void BotBrain::step(float dt, DmServer& server, BotOutput& output) {
    if (driver_.riding() && server.vehicle_of(self_.id) == nullptr) {
        get_out(server, Exit::PutOut);  // a wreck: the server put it out
    }

    // A fixed rotation: this bot's tick of every think_ticks (no clock, so a
    // seed replays).
    if ((tick_++ + phase_) % think_ticks == 0) {
        think(server, output);
    }

    driver_.tick(dt);
    decide_t_ -= dt;
    if (decide_t_ <= 0.0f) {
        decide_t_ = BotDriver::decide_every;
        decide(server);
    }

    if (!driver_.riding()) {
        move(dt, server, output);
    } else if (driver_.drive(dt, server, output, senses_, goals_)) {
        get_out(server, Exit::Asked);
    }

    gun_.step(dt, server, output, senses_, driver_);
    gun_.fade(dt);
    send_pose(dt, output);
}

void BotBrain::send_pose(float dt, BotOutput& output) {
    pose_t_ += dt;
    if (pose_t_ < pose_interval) {
        return;
    }

    pose_t_ = 0.0f;
    const player::PlayerController& body = self_.body;
    int flags = Vec3{body.velocity.x, 0.0f, body.velocity.z}.length() > 1.0f
                    ? DmProtocol::flag_moving
                    : 0;
    flags |= DmProtocol::weapon_bits(self_.weapon);
    if (gun_.firing()) {
        flags |= DmProtocol::flag_firing;
    }

    output.pose(self_.id, body.position, body.yaw, body.pitch, flags,
                driver_.heading());
}

void BotBrain::step_shots(float dt, DmServer& server, BotOutput& output) {
    shots_.step(dt, server, output);
}

std::vector<Vec3> BotBrain::path() const {
    return driver_.riding() ? driver_.path() : path_.ahead();
}

void BotBrain::think(DmServer& server, BotOutput& output) {
    senses_.tick_alerts();
    senses_.perceive(server);
    check_pickups(server, output);
    transition(server);
}

void BotBrain::hear(int source, const Vec3& at, NoiseKind kind) {
    senses_.hear(source, at, kind, driver_.vehicle());
}

// ---- nodes ----

void BotBrain::transition(DmServer& server) {
    if (driver_.riding()) {
        state_ = BotState::Ride;
        return;
    }

    const auto mine = server.players().find(self_.id);
    const float share = mine != server.players().end()
                            ? mine->second.health / DmProtocol::dos_health
                            : 1.0f;

    // Retreating: until healed, or long enough.
    if (state_ == BotState::Retreat) {
        retreat_t_ += BotSenses::think_interval;
        if (share < recover_share() && retreat_t_ < retreat_max) {
            return;
        }

        goals_.drop();
    }

    if (senses_.target().has_value() && senses_.target_visible()) {
        const auto enemy = server.players().find(*senses_.target());
        if (enemy != server.players().end() &&
            outmatched(share, enemy->second)) {
            state_ = BotState::Retreat;
            retreat_t_ = 0.0f;
            pick_retreat(server, enemy->second.position);
            return;
        }

        state_ = BotState::Fight;
        return;
    }

    if (senses_.target().has_value() || senses_.curious()) {
        state_ = BotState::Chase;
        return;
    }

    if (state_ != BotState::SeekItem) {
        state_ = BotState::SeekItem;
        goals_.drop();
    }

    // Seeking: weighed again every so often (the goal in hand counts a
    // little more).
    const bool rethink = goals_.rethink(BotSenses::think_interval);
    if (rethink && !goals_.vehicle().has_value()) {
        pick_goal(server);
    }
}

bool BotBrain::outmatched(float share, const DmPlayer& enemy) const {
    const float caution = self_.traits.caution;
    if (share < BotTraits::lerp(retreat_low, retreat_high, caution)) {
        return true;
    }

    const bool weak = BotArms::rank(self_.weapon) + weak_gap <=
                      BotArms::rank(enemy.weapon);
    return weak && share < BotTraits::lerp(weak_low, weak_high, caution);
}

float BotBrain::recover_share() const {
    return BotTraits::lerp(0.5f, 0.8f, self_.traits.caution);
}

void BotBrain::check_pickups(DmServer& server, BotOutput& output) {
    pickup_t_ += BotSenses::think_interval;
    if (pickup_t_ < pickup_interval) {
        return;
    }

    pickup_t_ = 0.0f;
    const Vec3 p = self_.body.position;
    for (const auto& entry : server.pickups()) {
        const DmPickup& item = entry.second;
        const Vec3 d = item.position - p;
        if (!item.taken && std::hypot(d.x, d.z) <= grab_across &&
            std::fabs(d.y) <= grab_vertical) {
            output.pickup(self_.id, entry.first);
        }
    }
}

void BotBrain::pick_goal(DmServer& server) {
    goals_.pick(server, GoalUse::Roam, self_.body.position,
                driver_.pick_from());
}

void BotBrain::pick_retreat(DmServer& server, const Vec3& enemy) {
    goals_.pick(server, GoalUse::Retreat, enemy, driver_.pick_from());
}

// ---- movement ----

void BotBrain::move(float dt, DmServer& server, BotOutput& output) {
    const Vec3 intent = leg(server, dt);
    BotLegs::Stride stride =
        legs_.plan(server, intent, goals_.vehicle(), path_, dt);

    // A fighter hops now and then (its jump trait).
    if (state_ == BotState::Fight && legs_.take_hop()) {
        stride.jump = true;
    }

    senses_.face(server, stride.to, dt);

    // RUN held unless it strolls.
    legs_.walk(server, stride,
               hurried() ? BotLegs::Gait::Run : BotLegs::Gait::Walk, dt);
    if (self_.body.fall_damage > 0.0f) {
        output.self_hit(self_.id, self_.body.fall_damage, self_.weapon);
        self_.body.fall_damage = 0.0f;
    }

    if (legs_.check_stuck(dt)) {
        on_stuck(server);
    }
}

Vec3 BotBrain::leg(DmServer& server, float dt) {
    switch (state_) {
        case BotState::Fight:
            return fight_move(server, dt);
        case BotState::Chase:
            return chase_move(server, dt);
        case BotState::Retreat:
            return retreat_move(server, dt);
        default:
            return seek_move(server, dt);
    }
}

void BotBrain::on_stuck(DmServer& server) {
    path_.replan();
    goals_.stuck(server.now());
    if (state_ == BotState::SeekItem && !goals_.vehicle().has_value()) {
        pick_goal(server);
    }

    if (state_ == BotState::Retreat && !goals_.goal().has_value()) {
        pick_retreat(server, senses_.last_seen());
    }

    if (state_ == BotState::Chase) {
        senses_.chase_stuck();
    }
}

// ---- the nodes' legs ----

bool BotBrain::hurried() const {
    // It runs unless it only strolls to a wander goal (or waits at a reached
    // one).
    return state_ != BotState::SeekItem || goals_.kind() == GoalKind::Item ||
           goals_.kind() == GoalKind::Vehicle;
}

Vec3 BotBrain::fight_move(DmServer& server, float dt) {
    // The weapon's range, strafing; still off to its vehicle unless the enemy
    // is close and nearer.
    const Vec3 p = self_.body.position;
    const auto found = senses_.target().has_value()
                           ? server.players().find(*senses_.target())
                           : server.players().end();
    const Vec3 to = found != server.players().end() ? found->second.position - p
                                                    : senses_.last_seen() - p;
    if (goals_.vehicle().has_value()) {
        const auto vehicle = server.vehicles().find(*goals_.vehicle());
        if (vehicle != server.vehicles().end() &&
            !enemy_first(server, vehicle->second.position)) {
            return to_vehicle(server, dt);
        }
    }

    return legs_.keep_distance(to, dt);
}

Vec3 BotBrain::chase_move(DmServer& server, float dt) {
    // A vehicle on the way is taken first: the chase goes on from its seat.
    if (goals_.vehicle().has_value()) {
        return to_vehicle(server, dt);
    }

    // To where the target was last seen (or the noise was); there, given up.
    const Vec3 at = senses_.hunted_place();
    if (flat(at - self_.body.position) > BotGoals::goal_reached) {
        return path_.toward(at, dt);
    }

    senses_.give_up();
    return Vec3{0.0f, 0.0f, 0.0f};
}

Vec3 BotBrain::retreat_move(DmServer& server, float dt) {
    if (goals_.vehicle().has_value()) {
        return to_vehicle(server, dt);
    }

    // To the health or armour picked (or away), a new pick once there.
    if (!goals_.goal().has_value() ||
        flat(*goals_.goal() - self_.body.position) < BotGoals::goal_reached) {
        pick_retreat(server, senses_.last_seen());
    }

    return to_goal(dt);
}

Vec3 BotBrain::seek_move(DmServer& server, float dt) {
    if (goals_.vehicle().has_value()) {
        return to_vehicle(server, dt);
    }

    // A camper waits a moment at a reached goal.
    if (goals_.camping()) {
        goals_.camp(dt);
        return Vec3{0.0f, 0.0f, 0.0f};
    }

    const Vec3 p = self_.body.position;
    if (goals_.goal().has_value() &&
        flat(*goals_.goal() - p) < BotGoals::goal_reached) {
        goals_.reached(server.now());
        if (goals_.camping()) {
            return Vec3{0.0f, 0.0f, 0.0f};
        }
    }

    // A new goal when reached or overdue (overdue: out of reach for now).
    if (!goals_.goal().has_value() || goals_.overdue(server.now())) {
        if (goals_.goal().has_value()) {
            goals_.avoid_overdue(server.now());
        }

        pick_goal(server);
    }

    return to_goal(dt);
}

Vec3 BotBrain::to_goal(float dt) {
    return goals_.goal().has_value() ? path_.toward(*goals_.goal(), dt)
                                     : Vec3{0.0f, 0.0f, 0.0f};
}

// ---- the ride ----

void BotBrain::decide(DmServer& server) {
    if (driver_.riding()) {
        if (driver_.wants_out(server, senses_)) {
            get_out(server, Exit::Asked);
        }
        return;
    }

    if (!goals_.vehicle().has_value()) {
        return;
    }

    // The vehicle went (taken, wrecked), was not reached in walk_for (on a
    // roof, behind a fence), or an enemy in sight came close (the fight is
    // now): another goal.
    goals_.walk(BotDriver::decide_every);
    const auto found = server.vehicles().find(*goals_.vehicle());
    const bool gone = found == server.vehicles().end() ||
                      found->second.driver != 0 || found->second.wrecked;
    if (gone || enemy_first(server, found->second.position)) {
        goals_.drop_vehicle();
        return;
    }

    if (goals_.walk_overdue()) {
        goals_.give_up_vehicle(server.now());
    }
}

bool BotBrain::enemy_first(DmServer& server, const Vec3& vehicle) const {
    // An enemy in sight within close_enemy and nearer than the vehicle: the
    // fight comes first (a nearer vehicle is fought from).
    if (!senses_.target().has_value() || !senses_.target_visible()) {
        return false;
    }

    const auto found = server.players().find(*senses_.target());
    if (found == server.players().end()) {
        return false;
    }

    // On foot against a vehicle: the seat first, whatever the distance.
    if (server.vehicle_of(*senses_.target()) != nullptr) {
        return false;
    }

    const float enemy = flat(found->second.position - self_.body.position);
    return enemy < BotOptions::close_enemy &&
           enemy < flat(vehicle - self_.body.position);
}

Vec3 BotBrain::to_vehicle(DmServer& server, float dt) {
    if (!goals_.vehicle().has_value()) {
        return Vec3{0.0f, 0.0f, 0.0f};
    }

    const auto found = server.vehicles().find(*goals_.vehicle());
    if (found == server.vehicles().end()) {
        return Vec3{0.0f, 0.0f, 0.0f};
    }
    const DmVehicle& vehicle = found->second;

    // In reach: the seat (the server's rules).
    const Vec3 p = self_.body.position;
    if ((p - vehicle.position).length() <= DmProtocol::vehicle_board_reach) {
        const bool seated = server.enter_vehicle(self_.id, vehicle.key);
        goals_.drop_vehicle();
        if (seated) {
            driver_.get_in(vehicle);
            state_ = BotState::Ride;
            goals_.drop();
        }

        return Vec3{0.0f, 0.0f, 0.0f};
    }

    // On foot to its nearer side.
    const Vec3 side{std::cos(vehicle.yaw), 0.0f, -std::sin(vehicle.yaw)};
    const Vec3 at_side = vehicle.position + side * board_side;
    const Vec3 other_side = vehicle.position - side * board_side;
    const Vec3 spot = (p - at_side).length_squared() <
                              (p - other_side).length_squared()
                          ? at_side
                          : other_side;
    return path_.toward(spot, dt);
}

void BotBrain::get_out(DmServer& server, Exit how) {
    if (how == Exit::Asked) {
        server.leave_vehicle(self_.id, self_.body.position, driver_.heading());
    }

    driver_.get_out(goals_.avoids(), server.now());
    goals_.left_seat();
    path_.forget();
    state_ = BotState::SeekItem;
}

}  // namespace skynet::net
