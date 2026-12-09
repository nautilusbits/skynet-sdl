#pragma once

// What a bot could go for, by value over travel time (Quake III's goal weights,
// ideas only).
//
//   value: health ∝ the bar missing, armour ∝ the armour missing, a better
//          weapon ∝ the ranks gained, ammo a little, a free vehicle (more when
//          enemies are far, the arena large), a spawn to wander to the least
//   score = value / (travel time + time_bias); the goal in hand x keep_goal
//   cheapest first: the straight-line hope bounds the nav path's score, at
//   most max_weighed paths

#include <optional>
#include <vector>

#include "net/bot_avoids.h"
#include "net/bot_claims.h"
#include "net/bot_path.h"
#include "net/bot_self.h"
#include "net/bot_travel.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"

namespace skynet::net {

/// What a roaming goal is.
enum class GoalKind {
    None,
    Item,
    Vehicle,
    Wander,
};

/// What a goal pick is for.
enum class GoalUse {
    /// Anything of value.
    Roam,
    /// Health and armour away from the enemy, else a spawn far from it.
    Retreat,
};

/// Where a pick is made from.
enum class PickFrom {
    /// On foot: vehicles too.
    Foot,
    /// On foot, just out of a seat: no vehicle for now.
    FootNoSeat,
    /// Driving: everything is straight ahead.
    Seat,
};

/// The goal in hand.
struct BotGoal {
    GoalKind kind = GoalKind::None;
    int key = 0;
    std::optional<retroeng::Vec3> at;
};

class BotOptions {
public:
    /// Seconds a goal out of reach is not sought.
    static constexpr float avoid_unreached = 15.0f;
    /// An enemy in sight this near keeps it on foot (the fight is now); one
    /// farther makes a vehicle worth more.
    static constexpr float close_enemy = 1200.0f;

    /// One goal weighed by a pick.
    struct Option {
        GoalKind kind = GoalKind::None;
        int key = 0;
        Vec3 at;
        float value = 0.0f;
        float hope = 0.0f;
        float time = 0.0f;
        bool weighed = false;
    };

    /// Every one must outlive it.
    BotOptions(BotSelf& self, const BotPath& path, BotTravel& travel,
               BotAvoids& avoids, BotClaims& claims)
        : self_(self),
          path_(path),
          travel_(travel),
          avoids_(avoids),
          claims_(claims) {}

    BotOptions(const BotOptions&) = delete;
    BotOptions& operator=(const BotOptions&) = delete;

    /// Weighs the items standing, the free vehicles and the spawns; null:
    /// nothing to go for. `in_hand` counts a little more; `enemy`: a retreat's.
    const Option* pick(DmServer& server, GoalUse use,
                       const retroeng::Vec3& enemy, PickFrom from,
                       const BotGoal& in_hand);

private:
    /// How a goal was found cut off: by this bot's search, or another bot's
    /// lately.
    enum class Found {
        Searched,
        Shared,
    };

    void offer_items(DmServer& server, GoalUse use, const retroeng::Vec3& enemy,
                     const BotGoal& in_hand);
    void offer_vehicles(DmServer& server, GoalUse use,
                        const retroeng::Vec3& enemy, const BotGoal& in_hand);
    void offer_spawns(DmServer& server, GoalUse use,
                      const retroeng::Vec3& enemy, const BotGoal& in_hand);
    void offer(GoalKind kind, int key, const retroeng::Vec3& at, float value,
               const BotGoal& in_hand);
    float item_value(int sprite, const DmPlayer* me, GoalUse use) const;

    std::optional<int> best(double now, PickFrom from);
    /// Seconds to `to` (a vehicle's driver: straight).
    float travel(const retroeng::Vec3& to, PickFrom from,
                 BotTravel::Reach& reach);
    /// Goal `o` is known cut off without a search: off the mesh the spawns
    /// reach (from a spot on it), or found so by another bot lately.
    bool cut_off(const Option& o);
    bool cut_off(const Option& o, double now);
    /// A goal no path reaches is not weighed again for a while, nor by the
    /// other bots for a shorter one: a search that fails floods the whole mesh.
    void unreachable(GoalKind kind, int key, Found how, double now);

    float nearest_enemy(DmServer& server) const;
    float arena_open(DmServer& server);

    BotSelf& self_;
    const BotPath& path_;
    BotTravel& travel_;
    BotAvoids& avoids_;
    BotClaims& claims_;
    std::vector<Option> options_;
    float arena_open_ = -1.0f;
    /// The bot stands on the mesh the spawns reach (BotClaims::reach).
    bool from_reached_ = false;
};

}  // namespace skynet::net
