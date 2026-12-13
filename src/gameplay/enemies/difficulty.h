#pragma once

// Port of SkyNet.Game/Enemies/Difficulty.cs: the four multipliers DIFFICULTY
// changes, and nothing else (FUN_0013bb00 copies four 16.16 values out of the
// table at 0x5c510, rows {1, 4, 7} for LOW/MED/HIGH; docs damage-hud.md): the
// robots' rate of fire, the damage the player's shots deal to machines, the
// damage projectiles deal to the player, and the armour's regeneration (a
// fraction of a full bar per second). The numbers are the Godot port's
// settings.gd table.

#include <string>
#include <vector>

#include "data/table_rows.h"

namespace retroeng {
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::enemies {

/// The difficulty settings, LOW / MEDIUM / HIGH.
enum class DifficultyLevel { Low, Medium, High };

struct Difficulty {
    float enemy_fire = 0.0f;
    float damage_to_enemy = 0.0f;
    float damage_to_player = 0.0f;
    float armour_regen = 0.0f;

    static const Difficulty low;
    static const Difficulty medium;
    static const Difficulty high;

    /// The multipliers of `level` in effect: the DOS ones, or a mod's
    /// tables/difficulty.json row.
    static Difficulty of(DifficultyLevel level);

    /// The DOS multipliers, `level` by `level`.
    static Difficulty dos(DifficultyLevel level);

    /// The level whose multipliers (`of`) `d` are; MEDIUM when none.
    static DifficultyLevel level_of(const Difficulty& d);

    /// The DOS multipliers as the difficulty table's rows (what a mod's file
    /// lies over).
    static data::TableFile<std::vector<data::DifficultyRow>> dos_table();

    /// The three levels' multipliers with the tables/difficulty.json of `mods`
    /// over the DOS ones, LOW to HIGH.
    static std::vector<Difficulty> load(retroeng::VirtualFileSystem* mods);

    bool operator==(const Difficulty& other) const {
        return enemy_fire == other.enemy_fire &&
               damage_to_enemy == other.damage_to_enemy &&
               damage_to_player == other.damage_to_player &&
               armour_regen == other.armour_regen;
    }
};

// Armour regen is the table's 16.16 word (0x0666, 0x03d7, 0x0333).
inline constexpr Difficulty Difficulty::low{0.25f, 1.5f, 0.75f,
                                            0x0666 / 65536.0f};
inline constexpr Difficulty Difficulty::medium{0.625f, 1.25f, 1.0f,
                                               0x03d7 / 65536.0f};
inline constexpr Difficulty Difficulty::high{1.0f, 1.0f, 1.0f,
                                             0x0333 / 65536.0f};

}  // namespace skynet::enemies
