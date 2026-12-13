// Port of SkyNet.Game/Net/DmBots.cs.

#include "net/dm_bots.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "gameplay/campaign/game_session.h"
#include "net/dm_arena.h"
#include "gameplay/player/player_start.h"

namespace skynet::net {

namespace {

int skill_count() {
    return static_cast<int>(BotSkill::levels.size());
}

}  // namespace

DmBots::DmBots(DmHost& host, retroeng::physics::CollisionWorld& world,
               const weapons::WeaponTable& table, int skill,
               std::optional<int> seed,
               std::shared_ptr<const navigation::NavMesh> nav,
               const BotRides& rides)
    : host_(host),
      world_(world),
      table_(table),
      skill_(std::clamp(skill, 0, skill_count() - 1)),
      seed_(seed ? *seed : static_cast<int>(std::random_device{}())),
      nav_(std::move(nav)),
      rides_(rides) {
    DmServer& server = host_.server();

    // The host wired its own senders before the bots came; C#'s events are
    // multicast, so chain behind them rather than replacing them.
    auto previous_added = server.player_added;
    server.player_added = [this, previous_added](const DmPlayer& p) {
        if (previous_added) {
            previous_added(p);
        }
        if (p.bot) {
            brain(p.id);
        }
    };

    auto previous_removed = server.player_removed;
    server.player_removed = [this, previous_removed](int id) {
        if (previous_removed) {
            previous_removed(id);
        }
        brains_.erase(id);
        rngs_.erase(id);
        claims_.release(id);
    };

    // A dead bot heads for no vehicle.
    auto previous_died = server.died;
    server.died = [this, previous_died](int victim, int killer, int weapon) {
        if (previous_died) {
            previous_died(victim, killer, weapon);
        }
        claims_.release(victim);
    };

    // A hit turns the bot it struck round (the attacker's place, after its
    // reaction).
    auto previous_hurt = server.hurt;
    server.hurt = [this, &server, previous_hurt](int victim, int attacker) {
        if (previous_hurt) {
            previous_hurt(victim, attacker);
        }
        if (BotBrain* b = brain_of(victim)) {
            b->hurt(attacker, server);
        }
    };

    // A weapon item a bot takes goes in its hand.
    auto previous_taken = server.pickup_taken;
    server.pickup_taken = [this, &server, previous_taken](int key, int by) {
        if (previous_taken) {
            previous_taken(key, by);
        }
        if (server.is_bot(by)) {
            const auto found = brains_.find(by);
            if (found != brains_.end()) {
                const auto item = server.pickups().find(key);
                if (item != server.pickups().end()) {
                    found->second->took(item->second, server.now());
                }
            }
        }
    };

    auto previous_respawned = server.respawned;
    server.respawned = [this, &server, previous_respawned](
                           int id, const DmSpawn& sp) {
        if (previous_respawned) {
            previous_respawned(id, sp);
        }
        if (server.is_bot(id)) {
            BotBrain& b = brain(id);
            // The class may have changed for this life.
            b.body().class_speed = server.speed_of(id);
            b.spawn(sp.feet, sp.yaw);
        }
    };

    std::vector<DmPlayer> bots;
    for (const auto& [id, p] : server.players()) {
        (void)id;
        if (p.bot) {
            bots.push_back(p);
        }
    }
    for (const DmPlayer& p : bots) {
        BotBrain& b = brain(p.id);
        if (p.alive) {
            b.spawn(p.position, p.yaw);
        }
    }
}

void DmBots::reseed(int seed) {
    seed_ = seed;
    for (auto& [id, rng] : rngs_) {
        rng.seed(stream_seed(id));
    }
}

std::uint32_t DmBots::stream_seed(int id) const {
    return static_cast<std::uint32_t>(seed_) * 7919u +
           static_cast<std::uint32_t>(id);
}

void DmBots::noise(int source, const Vec3& at, NoiseKind kind) {
    for (auto& [id, b] : brains_) {
        (void)id;
        b->hear(source, at, kind);
    }
}

BotBrain* DmBots::brain_of(int id) {
    const auto found = brains_.find(id);
    return found == brains_.end() ? nullptr : found->second.get();
}

std::unique_ptr<DmBots> DmBots::start(
    DmHost& host, retroeng::physics::CollisionWorld& world,
    const weapons::WeaponTable& table, std::optional<int> seed,
    std::shared_ptr<const navigation::NavMesh> nav, const BotRides& rides) {
    auto bots = std::make_unique<DmBots>(
        host, world, table, host.server().settings().bot_skill, seed,
        std::move(nav), rides);
    host.bots = bots.get();
    bots->add(host.server().settings().bots);
    return bots;
}

DmArena DmBots::cleared(const DmArena& arena,
                        campaign::GameSession& session) {
    DmArena out = arena;
    for (DmSpawn& sp : out.spawns) {
        sp.feet = PlayerStart::clear(session.world(), session.player().body(),
                                     sp.feet);
    }
    return out;
}

void DmBots::add(int count) {
    for (int i = 0; i < count; ++i) {
        host_.server().add_bot();
    }
}

void DmBots::step(double dt) {
    accum_ = std::min(accum_ + dt, static_cast<double>(max_catch_up * tick));
    DmServer& server = host_.server();
    while (accum_ >= tick) {
        accum_ -= tick;
        if (!server.match_running()) {
            continue;
        }

        flood(server);
        claims_.new_tick();

        for (auto& [id, b] : brains_) {
            const auto found = server.players().find(id);
            if (found != server.players().end() && found->second.alive) {
                b->step(tick, server, *this);
                // The others aim at where it is, not its last pose.
                found->second.position = b->body().position;
            }

            b->step_shots(tick, server, *this);
        }
    }
}

void DmBots::flood(DmServer& server) {
    if (claims_.reach.has_value() || nav_ == nullptr || server.spawns().empty()) {
        return;
    }

    std::vector<Vec3> spawns;
    for (const DmSpawn& sp : server.spawns()) {
        spawns.push_back(sp.feet);
    }
    claims_.reach = navigation::NavQuery(nav_).flood(spawns);
}

BotBrain& DmBots::brain(int id) {
    auto found = brains_.find(id);
    if (found == brains_.end()) {
        auto rng = rngs_.emplace(id, std::mt19937(stream_seed(id)));
        const auto player = host_.server().players().find(id);
        const std::string name =
            player != host_.server().players().end() ? player->second.name : "";
        auto b = std::make_unique<BotBrain>(
            id, skill_, world_, table_, rng.first->second, nav_, rides_,
            BotTraits::for_name(name), &claims_);
        // The class's pace (BALANCED's TERMINATOR runs at 0.9), as a player's
        // own body.
        b->body().class_speed = host_.server().speed_of(id);
        b->body().head_bob = player::HeadBob::Off;
        b->body().foot = player::FootRules::Arena;
        found = brains_.emplace(id, std::move(b)).first;
    }
    return *found->second;
}

void DmBots::pose(int id, const Vec3& feet, float yaw, float pitch,
                  int flags) {
    host_.bot_pose(id, feet, yaw, pitch, flags);
}

void DmBots::pose(int id, const Vec3& feet, float yaw, float pitch, int flags,
                  float car_yaw) {
    host_.bot_pose(id, feet, yaw, pitch, flags, car_yaw);
}

void DmBots::fire(int id, int weapon, const Vec3& from, const Vec3& dir) {
    host_.bot_fire(id, weapon, from, dir);
}

void DmBots::hit(int id, int victim, float points, int weapon) {
    host_.hit(victim, points, weapon, id);
}

void DmBots::self_hit(int id, float points, int weapon) {
    host_.hit(id, points, weapon, id);
}

void DmBots::pickup(int id, int key) {
    host_.request_pickup(key, id);
}

void DmBots::blast(int id, const Vec3& at) {
    noise(id, at, NoiseKind::Blast);
}

}  // namespace skynet::net
