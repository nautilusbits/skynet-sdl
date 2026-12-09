#pragma once

// What a bot's shots do: the rays, the bolts and shells in the air, the blasts
// (the DOS weapon's points, as a human player's weapon deals them).

#include <optional>
#include <vector>

#include "gameplay/weapons/weapon_data.h"
#include "net/bot_output.h"
#include "net/bot_self.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"

namespace skynet::net {

class BotShots {
public:
    explicit BotShots(BotSelf& self) : self_(self) {}

    BotShots(const BotShots&) = delete;
    BotShots& operator=(const BotShots&) = delete;

    /// Shots that struck somebody.
    int hits() const { return hits_; }
    /// Its bolts and shells still flying.
    int in_flight() const { return static_cast<int>(in_flight_.size()); }

    /// `weapon`'s `ammo` leaves `from` along `dir`: a bolt or a shell flies, a
    /// bullet strikes at once.
    void fire(DmServer& server, BotOutput& output, int weapon,
              const weapons::AmmoRecord& ammo, const retroeng::Vec3& from,
              const retroeng::Vec3& dir);

    /// The bot's bolts and shells (WeaponSystem::step_projectiles' rules): each
    /// flies its ammo's life (a shell under gravity, bouncing as DOS's 0x1233ea
    /// bounces); a body it reaches takes the ammo's points, and a blasting ammo
    /// goes off where it struck. Stepped while the bot is dead too: a shot in
    /// the air still counts (the server's dead-shot grace).
    void step_shots(float dt, DmServer& server, BotOutput& output);
    void step(float dt, DmServer& server, BotOutput& output);

    /// The middle of a player's body, or of the vehicle he drives.
    static retroeng::Vec3 centre_of(DmServer& server, const DmPlayer& player);

private:
    /// A shot in flight (a bolt or a lobbed shell), stepped as the weapons step
    /// theirs.
    struct Shot {
        int weapon = 0;
        const weapons::AmmoRecord* ammo = nullptr;
        Vec3 launched;
        Vec3 position;
        Vec3 velocity;
        float age = 0.0f;
    };

    void hitscan(DmServer& server, BotOutput& output, int weapon,
                 const weapons::AmmoRecord& ammo, const retroeng::Vec3& from,
                 const retroeng::Vec3& dir);
    /// The player the ray strikes first (the body sphere of a DmAvatar: radius
    /// 40 about the middle of 88 units, a driver's vehicle's sphere), short of
    /// the level, within `reach`; nullopt for a miss. `t` is where the ray
    /// stopped (a body, the level, or the reach).
    std::optional<int> strike(DmServer& server, const retroeng::Vec3& from,
                              const retroeng::Vec3& dir, float reach, float& t);
    void blast(DmServer& server, BotOutput& output, const retroeng::Vec3& at,
               float strength, std::optional<int> except, int weapon);
    void hit(BotOutput& output, int victim, float points, int weapon);

    BotSelf& self_;
    std::vector<Shot> in_flight_;
    int hits_ = 0;
};

}  // namespace skynet::net
