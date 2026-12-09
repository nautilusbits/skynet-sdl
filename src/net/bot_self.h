#pragma once

// What the parts of a bot's brain share: who it is, its body, the gun in its
// hand, the level about it and its random stream.

#include <array>
#include <cstddef>
#include <random>

#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_data.h"
#include "net/bot_traits.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"

namespace skynet::net {

using retroeng::Vec3;

/// A bot skill's base numbers (bot_brain.gd SKILL; its damage scale is gone: a
/// bot's hit is the DOS table's, as a human's).
struct BotSkill {
    /// Aim spread (degrees).
    float spread;
    /// Seconds before the first shot at a new face.
    float reaction;
    /// Seconds between bursts.
    float burst_pause;

    /// Skills 0-2.
    static const std::array<BotSkill, 3> levels;
};

/// Draws from a bot's random stream.
class BotDice {
public:
    explicit BotDice(std::mt19937& rng) : rng_(rng) {}

    /// A random integer in [0, max).
    int below(int max);
    /// In [0, 1).
    double unit();
    float range(float a, float b);

private:
    std::mt19937& rng_;
};

struct BotSelf {
    BotSelf(int id, int skill, retroeng::physics::CollisionWorld& world,
            const weapons::WeaponTable& table, std::mt19937& rng,
            const BotTraits& traits);

    /// A player's eye above the feet (dm_avatar.gd EYE_HEIGHT; the soldier's
    /// too).
    static constexpr float eye = player::PlayerController::eye_height;

    /// A body is blocked at the knee.
    static constexpr float knee_height = 30.0f;

    static Vec3 eye_of(const Vec3& feet) {
        return feet + Vec3{0.0f, eye, 0.0f};
    }

    const BotSkill& base() const {
        return BotSkill::levels[static_cast<std::size_t>(skill)];
    }

    /// Nothing of the level between the two points.
    bool can_see(const Vec3& from, const Vec3& to) const;
    /// Something of the level close over `at`.
    bool roofed(const Vec3& at) const;

    player::PlayerController body;
    const int id;
    /// 0-2.
    const int skill;
    retroeng::physics::CollisionWorld& world;
    const weapons::WeaponTable& table;
    const BotTraits traits;
    BotDice dice;
    /// The weapon record in hand.
    int weapon = 0;
};

}  // namespace skynet::net
