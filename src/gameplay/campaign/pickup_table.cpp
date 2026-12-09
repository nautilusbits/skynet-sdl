#include "gameplay/campaign/pickup_table.h"

#include <mutex>
#include <stdexcept>
#include <utility>

#include "retroeng/core/virtual_file_system.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"

namespace skynet::campaign {

namespace {

/// The DOS items in the table's order: sprite, pool, amount, heal, armour,
/// weapon, message key.
const std::vector<data::ItemRow>& dos_rows() {
    static const std::vector<data::ItemRow> rows{
        {25600, 0, 100, 0, 0, 3, "Str_50cal"},
        {25601, 0, 100, 0, 0, -1, "Str_Bullets"},
        {25602, 0, 25, 0, 0, -1, "Str_Bullet"},
        {25603, 8, 1, 0, 0, -1, "Str_Canister"},
        {25604, 9, 1, 0, 0, -1, "Str_Satchel"},
        {25605, 6, 1, 0, 0, -1, "Str_Molotov"},
        {25606, 2, 10, 0, 0, 5, "Str_GLaunch"},
        {25607, 2, 1, 0, 0, -1, "Str_Grenade"},
        {25608, 2, 1, 0, 0, -1, "Str_Grenade"},
        {25609, 4, 50, 0, 0, 8, "Str_LCann"},
        {25611, 4, 35, 0, 0, 7, "Str_LRifle"},
        {25612, 0, 50, 0, 0, 2, "Str_Machine"},
        {25613, 4, 100, 0, 0, 11, "Str_PprCann"},
        {25614, 2, 5, 0, 0, -1, "Str_Grenades"},
        {25615, 2, 5, 0, 0, -1, "Str_Grenades"},
        {25728, 5, 1, 0, 0, -1, "Str_Pipe"},
        {25729, 4, 50, 0, 0, 10, "Str_PprMed"},
        {25731, 4, 25, 0, 0, 9, "Str_PprSml"},
        {25733, 3, 2, 0, 0, 6, "Str_RLaunch"},
        {25734, 3, 1, 0, 0, -1, "Str_Rocket"},
        {25735, 1, 25, 0, 0, -1, "Str_Shell"},
        {25736, 1, 20, 0, 0, 4, "Str_Shotgun"},
        {25737, 0, 25, 0, 0, 1, "Str_Uzi"},
        {25738, 3, 5, 0, 0, -1, "Str_Rockets"},
        {27392, -1, 0, 0, 3277, -1, "Str_Armor1"},
        {27393, -1, 0, 0, 6554, -1, "Str_Armor2"},
        {27394, -1, 0, 0, 16384, -1, "Str_Armor3"},
        {27395, -1, 0, 0, 32768, -1, "Str_Armor4"},
        {27399, -1, 0, 50, 0, -1, "Str_Health4"},
        {27400, -1, 0, 25, 0, -1, "Str_Health3"},
        {27401, -1, 0, 10, 0, -1, "Str_Health2"},
        {27402, -1, 0, 5, 0, -1, "Str_Health1"},
        {27405, 4, 10, 0, 0, -1, "Str_EnergyC"},
        {27406, 4, 25, 0, 0, -1, "Str_EnergyB"},
    };
    return rows;
}

std::map<int, PickupItem> to_items(const std::vector<data::ItemRow>& rows) {
    std::map<int, PickupItem> items;
    for (const data::ItemRow& row : rows) {
        items[row.sprite] = PickupItem{row.pool, row.amount, row.heal,
                                       row.armour, row.weapon, row.message};
    }
    return items;
}

/// The loaded items, keyed by the mods they were loaded from.
struct Cache {
    std::mutex mutex;
    bool valid = false;
    const retroeng::VirtualFileSystem* mods = nullptr;
    std::shared_ptr<const std::map<int, PickupItem>> items;
};

Cache& cache() {
    static Cache value;
    return value;
}

}  // namespace

std::shared_ptr<const std::map<int, PickupItem>> PickupTable::items() {
    const std::shared_ptr<retroeng::VirtualFileSystem> mods =
        data::GameTables::mods();
    Cache& cached = cache();
    {
        std::lock_guard<std::mutex> lock(cached.mutex);
        if (cached.valid && cached.mods == mods.get()) {
            return cached.items;
        }
    }

    std::shared_ptr<const std::map<int, PickupItem>> value =
        std::make_shared<const std::map<int, PickupItem>>(
            load(mods.get()));
    {
        std::lock_guard<std::mutex> lock(cached.mutex);
        cached.valid = true;
        cached.mods = mods.get();
        cached.items = value;
    }
    return value;
}

data::TableFile<std::vector<data::ItemRow>> PickupTable::dos_table() {
    data::TableFile<std::vector<data::ItemRow>> file;
    file.table = data::table_names::items;
    file.address = "0x35800";
    file.source = "SKYNET.EXE v1.00";
    file.tool = "PickupTable";
    file.rows = dos_rows();
    return file;
}

std::map<int, PickupItem> PickupTable::load(
    retroeng::VirtualFileSystem* mods) {
    const std::vector<data::ItemRow> rows =
        data::GameTables::layer(data::table_names::items,
                                data::table_schemas::items(), dos_table(), mods)
            .rows;
    for (const data::ItemRow& row : rows) {
        if (dos().find(row.sprite) == dos().end()) {
            throw std::runtime_error("Table " +
                                     std::string(data::table_names::items) +
                                     ": sprite " + std::to_string(row.sprite) +
                                     " is not an item sprite");
        }
    }
    return to_items(rows);
}

const std::map<int, PickupItem>& PickupTable::dos() {
    static const std::map<int, PickupItem> items = to_items(dos_rows());
    return items;
}

}  // namespace skynet::campaign
