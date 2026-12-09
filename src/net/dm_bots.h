#pragma once

// Port of SkyNet.Game/Net/DmBots.cs: the server's bots (step 7 of
// docs/multiplayer.md, the Godot port's dm_game.gd gives each bot avatar a
// bot_brain.gd on the server): one BotBrain per bot player of the DmHost's
// server, stepped at a fixed 60 Hz on the host's clock (DmHost::update calls
// step()). Their poses, shots, hits and pickups go through the same host calls
// as the host's own player, so clients see them as any other body. A bot's
// brain follows its player: made when the server adds it, put at the server's
// spawn on every respawn, idle while dead, gone when removed.
//
// C# returns the DmBots from Start; here the caller owns it (unique_ptr) and
// the host keeps the raw pointer it steps.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>

#include "retroeng/physics/collision_world.h"
#include "net/bot_brain.h"
#include "net/bot_claims.h"
#include "net/bot_output.h"
#include "net/dm_host.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmArena;

class DmBots : public BotOutput {
public:
    static constexpr float tick = 1.0f / 60.0f;

    /// `seed` seeds every brain (with its id); nullopt = a random game.
    /// `nav`: the arena's mesh the bots path on (DmNav); null: they steer
    /// straight. `rides`: what they drive with (the jeep's mesh and the HK's
    /// ceiling; DmNav::rides); none: they walk everywhere.
    DmBots(DmHost& host, retroeng::physics::CollisionWorld& world,
           const weapons::WeaponTable& table, int skill,
           std::optional<int> seed = std::nullopt,
           std::shared_ptr<const navigation::NavMesh> nav = nullptr,
           const BotRides& rides = BotRides::none());

    DmBots(const DmBots&) = delete;
    DmBots& operator=(const DmBots&) = delete;

    int skill() const { return skill_; }

    /// The brains, by player id (highest first, as C#'s descending comparer).
    const std::map<int, std::unique_ptr<BotBrain>, std::greater<int>>& brains()
        const {
        return brains_;
    }

    BotBrain* brain_of(int id);

    /// The mesh the bots path on; null: they steer straight.
    const navigation::NavMesh* nav() const { return nav_.get(); }

    /// The jeep's mesh and the HK's ceiling the bots drive with.
    const BotRides& rides() const { return rides_; }

    /// The seed every brain's stream derives from: the one given, else one
    /// drawn once and kept (written into a host's network demo, so the match
    /// can be played again).
    int seed() const { return seed_; }

    /// A new seed for every brain's stream (a dedicated server's next round).
    void reseed(int seed);

    /// A gun fired or a blast went off at `at` (`source` the player): every
    /// brain within earshot hears it.
    void noise(int source, const Vec3& at, NoiseKind kind);

    /// Bots for `host` on `world`: the settings' count at the settings' skill,
    /// attached to the host (its DmHost::update steps them). Call it once the
    /// arena is up (the bots spawn at once).
    /// `rides`: the jeep's mesh and the HK's ceiling; none: they walk.
    static std::unique_ptr<DmBots> start(
        DmHost& host, retroeng::physics::CollisionWorld& world,
        const weapons::WeaponTable& table,
        std::optional<int> seed = std::nullopt,
        std::shared_ptr<const navigation::NavMesh> nav = nullptr,
        const BotRides& rides = BotRides::none());

    /// The arena's spawns nudged clear of the level by the campaign's
    /// PlayerStart::clear (a headless host builds the session for the bots:
    /// they walk the level's collision). The spots are the arena's.
    static DmArena cleared(const DmArena& arena,
                           campaign::GameSession& session);

    /// Adds `count` bots to the server (each spawns when the arena is up).
    void add(int count);

    /// The host's clock moved on by `dt`: the brains' fixed ticks.
    void step(double dt);

    // ---- BotOutput: the host's calls, as its own player makes them ----

    void pose(int id, const Vec3& feet, float yaw, float pitch,
              int flags) override;
    void pose(int id, const Vec3& feet, float yaw, float pitch, int flags,
              float car_yaw) override;
    void fire(int id, int weapon, const Vec3& from,
              const Vec3& dir) override;
    void hit(int id, int victim, float points, int weapon) override;
    void self_hit(int id, float points, int weapon) override;
    void pickup(int id, int key) override;
    void blast(int id, const Vec3& at) override;

private:
    BotBrain& brain(int id);
    /// Once the arena is up: the mesh its spawns reach, so no bot searches its
    /// way to a goal off it (a failed search floods the whole mesh).
    void flood(DmServer& server);
    /// The seed of bot `id`'s stream: unchecked(seed * 7919 + id), as C#'s
    /// int arithmetic wraps.
    std::uint32_t stream_seed(int id) const;

    DmHost& host_;
    retroeng::physics::CollisionWorld& world_;
    const weapons::WeaponTable& table_;
    int skill_ = 0;
    int seed_ = 0;
    std::map<int, std::unique_ptr<BotBrain>, std::greater<int>> brains_;
    /// The arena's mesh the brains path on (null: they steer straight).
    std::shared_ptr<const navigation::NavMesh> nav_;
    /// What they drive with (the jeep's mesh and the HK's ceiling).
    BotRides rides_;
    /// Goal picks a tick for all bots: a round's start spreads its picks over
    /// ticks.
    static constexpr int picks_per_tick = 2;
    /// Ticks a slow frame is caught up at most: more would make the next frame
    /// slow too.
    static constexpr int max_catch_up = 4;
    /// What the brains share.
    BotClaims claims_{picks_per_tick};
    /// The generators the brains hold references to; a std::map node keeps its
    /// address as long as it lives.
    std::map<int, std::mt19937, std::greater<int>> rngs_;
    double accum_ = 0.0;
};

}  // namespace skynet::net
