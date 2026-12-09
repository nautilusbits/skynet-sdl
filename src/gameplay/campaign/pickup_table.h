#pragma once

// Port of SkyNet.Game/Campaign/PickupTable.cs: the item table (SKYNET.EXE
// v1.00 0x35800; docs/game-logic/pickups.md) as the Godot port's generated
// pickup_data.gd ITEMS holds it: sprite index (bank << 7 | record) → effect.
// Handler 0x11d670 collects within 80 units across and 160 up or down, plays
// sound 179, and the pickup is always consumed. Keys match
// SpriteRules::items(). A mod's tables/items.json changes rows of dos() by
// sprite (docs/modding.md#tables).

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "data/table_rows.h"

namespace retroeng {
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::campaign {

/// One item of the table: the ammo pool and amount (pool -1 none), the heal
/// percentage, armour in 1/65536 of the bar, the weapon record granted and
/// selected (-1 none) and the STRINGS.PRS key of the "PICKED UP ..." line.
struct PickupItem {
    int pool = 0;
    int amount = 0;
    int heal_percent = 0;
    int armour = 0;
    int weapon = 0;
    std::string message_key;

    bool operator==(const PickupItem& other) const {
        return pool == other.pool && amount == other.amount &&
               heal_percent == other.heal_percent && armour == other.armour &&
               weapon == other.weapon && message_key == other.message_key;
    }
    bool operator!=(const PickupItem& other) const { return !(*this == other); }
};

class PickupTable {
public:
    /// Handler 0x11d670's reach: units across and up or down.
    static constexpr float grab_across = 80.0f;
    static constexpr float grab_vertical = 160.0f;
    /// The campaign's reach, eye to record, true 3D (v1.01 0x11d9b9: distance
    /// 0x14d775 <= 0x50).
    static constexpr float grab_reach = 80.0f;

    /// SKYNET.EXE's pickup handler (0x11d670) asks for sound 0xB3, past the
    /// 126 names of the sound table, so the port plays CLICK.RAW instead, as
    /// the Godot port's pickup.gd does.
    static constexpr int sound = 10;

    /// The items in effect: dos() with the mounted mods' rows.
    static std::shared_ptr<const std::map<int, PickupItem>> items();

    /// dos() as the items table's rows (what a mod's file lies over).
    static data::TableFile<std::vector<data::ItemRow>> dos_table();

    /// The items with the tables/items.json of `mods` laid over dos(); a row
    /// whose sprite is not a DOS item throws std::runtime_error.
    static std::map<int, PickupItem> load(
        retroeng::VirtualFileSystem* mods);

    /// The DOS items, sprite → effect.
    static const std::map<int, PickupItem>& dos();
};

}  // namespace skynet::campaign
