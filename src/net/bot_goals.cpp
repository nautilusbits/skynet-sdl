#include "net/bot_goals.h"

#include <algorithm>
#include <cmath>

#include "net/bot_math.h"

namespace skynet::net {

namespace {

using bot_math::flat;
using bot_math::tau;

/// The goal is weighed again every rethink_every s.
constexpr float rethink_every = 2.0f;
/// With nothing to go for: a point this far off.
constexpr float wander_far = 1500.0f;
/// Reached goals are not sought for this long (s); campers wait up to
/// camp_max.
constexpr float avoid_reached = 4.0f;
constexpr float camp_max = 3.0f;
/// Stuck this often on the way to an item: avoided.
constexpr int goal_stuck_max = 2;
/// A goal is overdue after twice its travel time and this.
constexpr float goal_slack = 4.0f;
/// A vehicle not reached in this long, or twice its path's run when longer
/// (the far overpass HK: stairs, a roof, a drop), is given up (s).
constexpr float walk_for = 20.0f;
/// Stuck this often on the way to a vehicle: given up.
constexpr int walk_stuck_max = 3;

}  // namespace

BotGoals::BotGoals(BotSelf& self, BotPath& path, BotClaims& claims)
    : self_(self),
      claims_(claims),
      travel_(self, path),
      options_(self, path, travel_, avoids_, claims) {}

void BotGoals::spawn() {
    drop_vehicle();
    goal_.at.reset();
    goal_.kind = GoalKind::None;
    camp_t_ = 0.0f;
}

void BotGoals::left_seat() {
    vehicle_.reset();
    goal_.at.reset();
    goal_.kind = GoalKind::None;
}

void BotGoals::pick(DmServer& server, GoalUse use, const Vec3& enemy,
                    PickFrom from) {
    // The tick's picks are spent (a round's start: every bot at once): this
    // one waits a tick.
    if (!claims_.take_pick()) {
        return;
    }

    rethink_t_ = rethink_every;
    picks_++;
    const Vec3 p = self_.body.position;
    const BotOptions::Option* o =
        options_.pick(server, use, enemy, from, goal_);
    if (o == nullptr) {
        const float a = static_cast<float>(self_.dice.unit()) * tau;
        set(GoalKind::Wander, -1,
            p + Vec3{std::cos(a), 0.0f, std::sin(a)} * wander_far,
            wander_far / player::PlayerController::run_speed, server.now());
        return;
    }

    set(o->kind, o->key, o->at, o->weighed ? o->time : travel_.straight(o->at),
        server.now());
}

void BotGoals::set(GoalKind kind, int key, const Vec3& at, float travel_time,
                   double now) {
    if (kind != goal_.kind || key != goal_.key) {
        goal_stuck_ = 0;
    }

    goal_ = BotGoal{kind, key, at};
    due_ = now + static_cast<double>(travel_time * 2.0f + goal_slack);
    if (kind != GoalKind::Vehicle) {
        drop_vehicle();
        return;
    }

    claims_.claim(key, self_.id);
    vehicle_ = key;
    walk_t_ = std::max(walk_for, travel_time * 2.0f);
    walk_stuck_ = 0;
}

bool BotGoals::rethink(float dt) {
    rethink_t_ -= dt;
    return rethink_t_ <= 0.0f;
}

void BotGoals::reached(double now) {
    avoid(avoid_reached, now);
    goal_.at.reset();
    camp_t_ = self_.dice.unit() < static_cast<double>(self_.traits.camp)
                  ? self_.dice.range(0.5f, camp_max) * self_.traits.camp
                  : 0.0f;
}

void BotGoals::stuck(double now) {
    // Stuck on the way to a vehicle again and again: it is out of reach.
    if (vehicle_.has_value() && ++walk_stuck_ >= walk_stuck_max) {
        give_up_vehicle(now);
    }

    // Stuck again and again on the way to an item (a prop the mesh does not
    // know, a leg it cannot climb): out of reach for a while, longer each
    // time.
    if (goal_.kind == GoalKind::Item && ++goal_stuck_ >= goal_stuck_max) {
        avoid(avoids_.strike_item(goal_.key), now);
        goal_.at.reset();
    }
}

void BotGoals::avoid(float seconds, double now) {
    if (goal_.kind == GoalKind::Item) {
        avoids_.extend_item(goal_.key, now + seconds);
    }
}

void BotGoals::drop_vehicle() {
    if (vehicle_.has_value() && goal_.kind == GoalKind::Vehicle) {
        goal_.at.reset();
        goal_.kind = GoalKind::None;
    }

    vehicle_.reset();
    claims_.release(self_.id);
}

void BotGoals::give_up_vehicle(double now) {
    if (!vehicle_.has_value()) {
        return;
    }

    avoids_.set_vehicle(*vehicle_, now + avoids_.strike_vehicle(*vehicle_));
    drop_vehicle();
}

}  // namespace skynet::net
