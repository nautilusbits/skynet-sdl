#pragma once

// The guns the bots carry: which, how good, at what range.

#include <array>
#include <optional>

#include "gameplay/weapons/weapon_data.h"

namespace skynet::net {

class BotArms {
public:
    /// The weapon records a bot starts a life with: UZI, ASSAULT RIFLE, MACHINE
    /// GUN, SHOTGUN, LASER RIFLE (bot_brain.gd WEAPON_CHOICES).
    static constexpr std::array<int, 5> choices{1, 2, 3, 4, 7};

    /// The ranks there are.
    static constexpr int ranks = 12;

    /// The preferred engagement distance per weapon record (bot_brain.gd
    /// RANGE_FOR).
    static float range_for(int weapon);

    /// A weapon record a bot can carry and fire: the on-foot guns 1-12 (no
    /// pipe, no motion detector, no thrown items).
    static bool carries(int weapon);

    /// Where `weapon` stands in the bots' order from worst to best (-1 none);
    /// a vehicle's gun tops it.
    static int rank(int weapon);

    /// The weapon record item `sprite` puts in the hand that holds `held`: one
    /// it can carry (as the soldier's pickup selects the weapon it grants), and
    /// no worse; nullopt: the ammo is all it takes.
    static std::optional<int> taken(int sprite, int held,
                                    const weapons::WeaponTable& table);
};

}  // namespace skynet::net
