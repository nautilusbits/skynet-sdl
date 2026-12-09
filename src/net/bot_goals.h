#pragma once

// The goal a bot has in hand: picked by BotOptions, walked to, reached, given
// up. A vehicle picked is claimed until it is reached or dropped.

#include <optional>

#include "net/bot_avoids.h"
#include "net/bot_claims.h"
#include "net/bot_options.h"
#include "net/bot_path.h"
#include "net/bot_self.h"
#include "net/bot_travel.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"

namespace skynet::net {

class BotGoals {
public:
    /// A goal this near is reached.
    static constexpr float goal_reached = 120.0f;

    /// Every one must outlive it.
    BotGoals(BotSelf& self, BotPath& path, BotClaims& claims);

    BotGoals(const BotGoals&) = delete;
    BotGoals& operator=(const BotGoals&) = delete;

    /// The roaming goal, if any.
    const std::optional<retroeng::Vec3>& goal() const { return goal_.at; }
    GoalKind kind() const { return goal_.kind; }
    /// The vehicle walked to, if any.
    const std::optional<int>& vehicle() const { return vehicle_; }
    BotAvoids& avoids() { return avoids_; }
    const BotTravel& travel() const { return travel_; }
    /// Picks made.
    int picks() const { return picks_; }

    /// A new life: no goal.
    void spawn();
    /// No goal in hand.
    void drop() { goal_.at.reset(); }
    /// Out of a seat: no goal, no vehicle.
    void left_seat();

    /// The best of the items standing, the free vehicles and the spawns by
    /// value over travel time; with none, a point wander_far away. The tick's
    /// picks spent: this one waits.
    void pick(DmServer& server, GoalUse use, const retroeng::Vec3& enemy,
              PickFrom from);

    /// The clock of rethinking moves on; true when the goal is to be weighed
    /// again.
    bool rethink(float dt);
    /// The goal was not reached in its time.
    bool overdue(double now) const { return now > due_; }
    /// The goal is out of reach for now.
    void avoid_overdue(double now) {
        avoid(BotOptions::avoid_unreached, now);
    }
    /// Not sought again for a while (an item not grabbed is out of reach); a
    /// camper waits there up to camp_max s.
    void reached(double now);
    /// Waits at a reached goal.
    bool camping() const { return camp_t_ > 0.0f; }
    void camp(float dt) { camp_t_ -= dt; }
    void end_camp() { camp_t_ = 0.0f; }
    /// Stuck on the way.
    void stuck(double now);

    // ---- the vehicle walked to ----

    /// No vehicle in view any more.
    void drop_vehicle();
    /// The vehicle walked to is out of reach (not reached in time, stuck on the
    /// way): not sought for avoid_stuck s x its strikes (a seat on a deck the
    /// mesh only seems to reach).
    void give_up_vehicle(double now);
    /// The walk's clock moves on.
    void walk(float dt) { walk_t_ -= dt; }
    bool walk_overdue() const { return walk_t_ <= 0.0f; }

private:
    void set(GoalKind kind, int key, const retroeng::Vec3& at,
             float travel_time, double now);
    void avoid(float seconds, double now);

    BotSelf& self_;
    BotClaims& claims_;
    BotAvoids avoids_;
    BotTravel travel_;
    BotOptions options_;
    BotGoal goal_;
    double due_ = 0.0;
    float rethink_t_ = 0.0f;
    float camp_t_ = 0.0f;
    int goal_stuck_ = 0;
    int picks_ = 0;
    std::optional<int> vehicle_;
    int walk_stuck_ = 0;
    float walk_t_ = 0.0f;
};

}  // namespace skynet::net
