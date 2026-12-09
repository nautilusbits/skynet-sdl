#include "net/bot_arms.h"

#include <algorithm>
#include <cstddef>

#include "gameplay/campaign/pickup_table.h"

namespace skynet::net {

namespace {

/// The weapon records from worst to best: a bot never swaps down. (UZI,
/// SHOTGUN, ASSAULT RIFLE, MACHINE GUN, GRENADE LAUNCHER, LASER RIFLE, small
/// PLASMA, LASER CANNON, medium PLASMA, ROCKET LAUNCHER, PLASMA CANNON, SUPER
/// UZI.)
constexpr std::array<int, BotArms::ranks> preference{
    1, 4, 2, 3, 5, 7, 9, 8, 10, 6, 11, weapons::WeaponTable::super_uzi};

}  // namespace

float BotArms::range_for(int weapon) {
    switch (weapon) {
        case 1:
            return 700.0f;
        case 2:
            return 1100.0f;
        case 3:
            return 1000.0f;
        case 4:
            return 350.0f;
        case 5:
            return 900.0f;
        case 6:
            return 1500.0f;
        case 7:
        case 8:
            return 1400.0f;
        case 9:
            return 1000.0f;
        case 10:
        case 11:
            return 1200.0f;
        case 12:
            return 700.0f;
        default:
            return 800.0f;
    }
}

bool BotArms::carries(int weapon) {
    return weapon >= 1 && weapon <= weapons::WeaponTable::super_uzi;
}

int BotArms::rank(int weapon) {
    if (weapon >= weapons::WeaponTable::first_vehicle) {
        return ranks;
    }

    const auto found = std::find(preference.begin(), preference.end(), weapon);
    return found != preference.end()
               ? static_cast<int>(found - preference.begin())
               : -1;
}

std::optional<int> BotArms::taken(int sprite, int held,
                                  const weapons::WeaponTable& table) {
    const auto items = campaign::PickupTable::items();
    const auto found = items->find(sprite);
    if (found == items->end()) {
        return std::nullopt;
    }

    const int weapon = found->second.weapon;
    if (!carries(weapon) ||
        table.ammo_of(table.weapons[static_cast<std::size_t>(weapon)]) ==
            nullptr) {
        return std::nullopt;
    }

    if (rank(weapon) < rank(held)) {
        return std::nullopt;  // never a swap down: the ammo is all it takes
    }

    return weapon;
}

}  // namespace skynet::net
