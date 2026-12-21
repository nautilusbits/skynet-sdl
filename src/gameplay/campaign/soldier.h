#pragma once

// Port of SkyNet.Game/Campaign/Soldier.cs: the soldier's health and armour
// (docs/game-logic/damage-hud.md): 1000 points; armour 0..1 wears by
// 82/65536 per point of a hit and lets (1 - armour) of it through; no
// invulnerability frames. A blast target through WeaponSystem::player.

#include <functional>

#include "gameplay/hud/hud_state.h"
#include "gameplay/weapons/damage.h"
#include "retroeng/core/math.h"

namespace skynet::player {
class PlayerController;
}

namespace skynet::campaign {

class Soldier : public Damageable {
public:
    static constexpr float max_health =
        static_cast<float>(hud::HudRecords::soldier_health);
    static constexpr float armour_wear = 82.0f / 65536.0f;
    /// A full armour bar.
    static constexpr float max_armour = 1.0f;

    explicit Soldier(player::PlayerController& player) : player_(&player) {}

    float health = max_health;
    /// The full bar of the game played: a deathmatch's is DOS's 150.
    float full_health = max_health;
    /// 0..1 of the bar.
    float armour = 0.0f;
    /// Takes no damage (a scripted run, a cheat).
    bool god = false;

    /// Called with the health a hit took (the gamepad's vibration).
    std::function<void(float)> wounded;
    /// Called when a hit that is not silent leaves the soldier alive (DOS's
    /// pain grunt, FUN_00122b52).
    std::function<void()> pained;

    /// Called when any hit taken here leaves the soldier alive, silent ones
    /// too (DOS's red flash, HitFlash); null: nothing listens.
    std::function<void()> survived;
    /// A network deathmatch: the server owns the bar, so every hit the soldier
    /// takes here (his own blast, a fall, the water) goes to it as points
    /// before the armour, and the bar comes back in the server's answer.
    /// Null: the campaign, the hit is taken here.
    std::function<void(float)> remote;

    retroeng::Vec3 centre() const override;
    /// A blast measures its distance to his eye (0x124a40).
    retroeng::Vec3 blast_origin() const override;
    float radius() const override { return 0.0f; }
    bool alive() const override { return health > 0.0f; }
    /// A blast also shoves him: unit(eye - blast) x points >> 9 into his 8.8
    /// speed, half the points in u/s (0x124b0c).
    void take_damage(const Damage& damage) override;
    float crouch() const override;

    /// A hit of `points` through the armour (handler 0x122b52). The soldier
    /// grunts on every hit he lives through except the silent ones: the
    /// water's and the radiation's.
    void hurt(float points, bool silent = false);
    /// A drowning hit: silent, and DOS clears the red flash after it
    /// (0x12eb86: and [0x2f17a], -2), so the screen stays clear.
    void drown(float points);

    /// A health pickup: a percentage of the bar, capped at the bar.
    void heal_percent(int percent);
    void add_armour(float fraction);

    /// Mission start: full health, no armour.
    void reset();

    player::PlayerController& player() const noexcept { return *player_; }

private:
    static constexpr float shove_per_point = 0.5f;

    enum class Voice { Grunt, Silent };
    enum class Flash { Shown, Cleared };

    void take(float points, Voice voice, Flash flash);

    player::PlayerController* player_ = nullptr;
};

}  // namespace skynet::campaign
