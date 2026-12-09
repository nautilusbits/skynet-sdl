#include "net/bot_options.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include "gameplay/campaign/pickup_table.h"
#include "gameplay/vehicles/hull.h"
#include "net/bot_arms.h"
#include "net/bot_math.h"
#include "net/dm_avatar.h"

namespace skynet::net {

namespace {

using bot_math::flat;

constexpr float health_weight = 3.0f;
constexpr float armour_weight = 2.0f;
constexpr float weapon_weight = 2.5f;
constexpr float ammo_value = 0.3f;
constexpr float vehicle_weight = 3.0f;
constexpr float wander_value = 0.1f;
/// Health and armour count by the bar they fill: a quarter of it is worth the
/// weight.
constexpr float fill_scale = 4.0f;
/// Armour on an item is in 1/65536 of the bar.
constexpr float armour_unit = 65536.0f;
/// Seconds added to every travel time (a goal at the feet is not infinitely
/// good).
constexpr float time_bias = 1.0f;
/// The goal in hand counts this much more (no flip-flop between two near
/// equals).
constexpr float keep_goal = 1.3f;
/// Nav paths weighed a pick at most.
constexpr int max_weighed = 6;
/// A vehicle's worth grows by far_bonus with the enemies far (far_enemy) and by
/// open_bonus on an arena large_arena across.
constexpr float far_bonus = 1.0f;
constexpr float far_enemy = 4000.0f;
constexpr float open_bonus = 0.5f;
constexpr float large_arena = 12000.0f;
/// An HK is worth this much more than a jeep (it flies over the fight, rockets
/// ready).
constexpr float hk_bonus = 1.25f;
/// Items nearer than this are being walked over; farther than item_far not
/// looked at.
constexpr float item_near = 150.0f;
constexpr float item_far = 9000.0f;
constexpr float spawn_near = 300.0f;
/// The other bots skip a goal found cut off this long (s).
constexpr double shared_unreached = 10.0;
/// An item retreated to that lies towards the enemy is worth this share.
constexpr float towards_enemy = 0.3f;
/// A parked vehicle's roof is looked for this far over its own hull (its
/// collider).
constexpr float roof_clear = 10.0f;
/// None boarded below this share of the hull.
constexpr float board_hull = 0.4f;

}  // namespace

const BotOptions::Option* BotOptions::pick(DmServer& server, GoalUse use,
                                           const Vec3& enemy, PickFrom from,
                                           const BotGoal& in_hand) {
    navigation::NavQuery* nav = path_.query();
    from_reached_ =
        nav != nullptr && claims_.reach.has_value() &&
        claims_.reach->count(nav->end_poly(self_.body.position)) != 0;
    travel_.start_pick();
    options_.clear();
    offer_items(server, use, enemy, in_hand);

    // A seat is also the way out of a losing fight on foot (the hull takes the
    // hits).
    if (from == PickFrom::Foot) {
        offer_vehicles(server, use, enemy, in_hand);
    }

    offer_spawns(server, use, enemy, in_hand);
    const std::optional<int> chosen = best(server.now(), from);
    return chosen.has_value()
               ? &options_[static_cast<std::size_t>(*chosen)]
               : nullptr;
}

void BotOptions::offer_items(DmServer& server, GoalUse use, const Vec3& enemy,
                             const BotGoal& in_hand) {
    // The items standing, not too near, not too far, not avoided.
    const Vec3 p = self_.body.position;
    const auto mine = server.players().find(self_.id);
    const DmPlayer* me =
        mine != server.players().end() ? &mine->second : nullptr;
    for (const auto& [key, item] : server.pickups()) {
        const float d = flat(item.position - p);
        if (item.taken || d < item_near || d > item_far ||
            avoids_.item(key, server.now())) {
            continue;
        }

        float value = item_value(item.sprite, me, use);
        if (use == GoalUse::Retreat &&
            flat(item.position - enemy) < flat(p - enemy)) {
            value *= towards_enemy;
        }

        offer(GoalKind::Item, key, item.position, value, in_hand);
    }
}

void BotOptions::offer_spawns(DmServer& server, GoalUse use, const Vec3& enemy,
                              const BotGoal& in_hand) {
    // The spawns to wander to (in a retreat: far from the enemy).
    const Vec3 p = self_.body.position;
    const std::vector<DmSpawn>& spawns = server.spawns();
    for (std::size_t i = 0; i < spawns.size(); ++i) {
        const Vec3 sp = spawns[i].feet;
        if (flat(sp - p) <= spawn_near) {
            continue;
        }

        const float far = use == GoalUse::Retreat
                              ? flat(sp - enemy) / far_enemy
                              : self_.dice.range(0.5f, 1.5f);
        offer(GoalKind::Wander, static_cast<int>(i), sp, wander_value * far,
              in_hand);
    }
}

void BotOptions::offer_vehicles(DmServer& server, GoalUse use,
                                const Vec3& enemy, const BotGoal& in_hand) {
    // Every free whole vehicle under open sky that no other bot heads for and
    // this one has not given up on.
    const float like = BotTraits::lerp(0.4f, 1.6f, self_.traits.vehicle_like);
    const float far = std::clamp(
        (nearest_enemy(server) - close_enemy) / (far_enemy - close_enemy), 0.0f,
        1.0f);
    const float worth = vehicle_weight * like *
                        (1.0f + far_bonus * far +
                         open_bonus * arena_open(server));
    for (const auto& [key, v] : server.vehicles()) {
        const float full = vehicles::Hull::points_for(v.kind);
        const Vec3 roof_probe =
            v.position +
            Vec3{0.0f, 2.0f * DmAvatar::vehicle_radius(v.kind) + roof_clear,
                 0.0f};
        if (v.driver != 0 || v.wrecked || v.hull < board_hull * full ||
            claims_.taken_by_other(v.key, self_.id) ||
            avoids_.vehicle(v.key, server.now()) ||
            self_.roofed(roof_probe)) {
            continue;
        }

        float kind = v.kind == missions::VehicleMode::Hk ? hk_bonus : 1.0f;
        if (use == GoalUse::Retreat &&
            flat(v.position - enemy) < flat(self_.body.position - enemy)) {
            kind *= towards_enemy;
        }
        offer(GoalKind::Vehicle, v.key, v.position,
              worth * kind * v.hull / full, in_hand);
    }
}

float BotOptions::item_value(int sprite, const DmPlayer* me,
                             GoalUse use) const {
    const auto items = campaign::PickupTable::items();
    const auto found = items->find(sprite);
    if (found == items->end()) {
        return 0.0f;
    }

    const campaign::PickupItem& fx = found->second;
    const float focus = BotTraits::lerp(0.6f, 1.4f, self_.traits.item_focus);
    const float health =
        me != nullptr ? me->health / DmProtocol::dos_health : 1.0f;
    if (fx.heal_percent > 0) {
        const float careful = BotTraits::lerp(0.7f, 1.3f, self_.traits.caution);
        return health_weight *
               std::min(static_cast<float>(fx.heal_percent) / 100.0f,
                        1.0f - health) *
               fill_scale * careful * focus;
    }

    if (fx.armour > 0) {
        const float armour = me != nullptr ? me->armour : 0.0f;
        return armour_weight *
               std::min(static_cast<float>(fx.armour) / armour_unit,
                        1.0f - armour) *
               fill_scale * focus;
    }

    if (use == GoalUse::Retreat) {
        return 0.0f;
    }

    const int gain =
        BotArms::carries(fx.weapon)
            ? BotArms::rank(fx.weapon) - BotArms::rank(self_.weapon)
            : 0;
    return gain > 0 ? weapon_weight *
                          (0.5f + static_cast<float>(gain) /
                                      static_cast<float>(BotArms::ranks)) *
                          focus
                    : ammo_value * focus;
}

void BotOptions::offer(GoalKind kind, int key, const Vec3& at, float value,
                       const BotGoal& in_hand) {
    // Its hope is its score over the straight line (the best it can be).
    if (value <= 0.0f) {
        return;
    }

    const bool same = kind == in_hand.kind && key == in_hand.key &&
                      in_hand.at.has_value();
    value *= same ? keep_goal : 1.0f;
    const float hope =
        value / (flat(at - self_.body.position) /
                     player::PlayerController::run_speed +
                 time_bias);
    Option o;
    o.kind = kind;
    o.key = key;
    o.at = at;
    o.value = value;
    o.hope = hope;
    options_.push_back(o);
}

std::optional<int> BotOptions::best(double now, PickFrom from) {
    // Weighed (a nav path) in order of hope until no hope beats the best score
    // or max_weighed were weighed.
    std::optional<int> best_index;
    float best_score = 0.0f;
    for (int n = 0; n < max_weighed; n++) {
        int next = -1;
        for (int i = 0; i < static_cast<int>(options_.size()); i++) {
            const Option& o = options_[static_cast<std::size_t>(i)];
            if (!o.weighed &&
                (next < 0 ||
                 o.hope > options_[static_cast<std::size_t>(next)].hope)) {
                next = i;
            }
        }

        if (next < 0 ||
            options_[static_cast<std::size_t>(next)].hope <= best_score) {
            break;
        }

        Option& o = options_[static_cast<std::size_t>(next)];
        BotTravel::Reach reach = BotTravel::Reach::Cut;
        float t = std::numeric_limits<float>::max();
        if (!cut_off(o, now)) {
            t = travel(o.at, from, reach);
            if (reach == BotTravel::Reach::Cut) {
                unreachable(o.kind, o.key, Found::Searched, now);
            }
        }

        o.weighed = true;
        o.time = t;

        // The pick's search budget is spent: the best weighed so far.
        if (reach == BotTravel::Reach::Unknown) {
            break;
        }

        if (reach == BotTravel::Reach::Cut) {
            continue;
        }

        const float score = o.value / (t + time_bias);
        if (score > best_score) {
            best_index = next;
            best_score = score;
        }
    }

    return best_index;
}

float BotOptions::travel(const Vec3& to, PickFrom from,
                         BotTravel::Reach& reach) {
    if (from != PickFrom::Seat) {
        return travel_.time(to, reach);
    }

    reach = BotTravel::Reach::Yes;
    return travel_.straight(to);
}

bool BotOptions::cut_off(const Option& o, double now) {
    if (from_reached_ && claims_.reach.has_value() &&
        claims_.reach->count(path_.query()->end_poly(o.at)) == 0) {
        return true;
    }

    if (!claims_.unreached(static_cast<int>(o.kind), o.key, now)) {
        return false;
    }

    unreachable(o.kind, o.key, Found::Shared, now);
    return true;
}

void BotOptions::unreachable(GoalKind kind, int key, Found how, double now) {
    const double until = now + avoid_unreached;
    if (how == Found::Searched) {
        claims_.mark_unreached(static_cast<int>(kind), key,
                                now + shared_unreached);
    }

    if (kind == GoalKind::Item) {
        avoids_.extend_item(key, until);
        return;
    }

    if (kind == GoalKind::Vehicle) {
        avoids_.extend_vehicle(key, until);
    }
}

float BotOptions::nearest_enemy(DmServer& server) const {
    float best_d = std::numeric_limits<float>::infinity();
    for (const auto& [pid, player] : server.players()) {
        if (pid != self_.id && player.alive) {
            best_d =
                std::min(best_d, flat(player.position - self_.body.position));
        }
    }
    return best_d;
}

float BotOptions::arena_open(DmServer& server) {
    // 0..1: how large the arena is (its spawns' and items' spread over
    // large_arena), once.
    if (arena_open_ >= 0.0f) {
        return arena_open_;
    }

    float lo_x = std::numeric_limits<float>::max();
    float lo_z = lo_x;
    float hi_x = std::numeric_limits<float>::lowest();
    float hi_z = hi_x;
    const auto grow = [&](const Vec3& at) {
        lo_x = std::min(lo_x, at.x);
        lo_z = std::min(lo_z, at.z);
        hi_x = std::max(hi_x, at.x);
        hi_z = std::max(hi_z, at.z);
    };
    for (const DmSpawn& sp : server.spawns()) {
        grow(sp.feet);
    }
    for (const auto& entry : server.pickups()) {
        grow(entry.second.position);
    }

    arena_open_ =
        hi_x >= lo_x
            ? std::clamp(std::max(hi_x - lo_x, hi_z - lo_z) / large_arena, 0.0f,
                         1.0f)
            : 0.0f;
    return arena_open_;
}

}  // namespace skynet::net
