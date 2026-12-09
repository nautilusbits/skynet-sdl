#include "gameplay/enemies/difficulty.h"

#include <algorithm>
#include <charconv>
#include <mutex>
#include <stdexcept>
#include <string>

#include "retroeng/core/virtual_file_system.h"
#include "core/number_text.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"

namespace skynet::enemies {

namespace {

/// The float's shortest decimal as a double (0.015f -> 0.015, not
/// 0.014999999664723873), as the C# table writer does.
double exact(float value) {
    char buffer[64];
    const auto written = std::to_chars(buffer, buffer + sizeof(buffer), value);
    double out = 0.0;
    parse_double(buffer, written.ptr, out);
    return out;
}

/// The loaded levels, keyed by the mods they were loaded from.
struct Cache {
    std::mutex mutex;
    bool valid = false;
    const retroeng::VirtualFileSystem* mods = nullptr;
    std::vector<Difficulty> levels;
};

Cache& cache() {
    static Cache value;
    return value;
}

}  // namespace

Difficulty Difficulty::dos(DifficultyLevel level) {
    switch (level) {
        case DifficultyLevel::Low:
            return low;
        case DifficultyLevel::High:
            return high;
        case DifficultyLevel::Medium:
        default:
            return medium;
    }
}

std::vector<Difficulty> Difficulty::load(retroeng::VirtualFileSystem* mods) {
    Cache& cached = cache();
    {
        std::lock_guard<std::mutex> lock(cached.mutex);
        if (cached.valid && cached.mods == mods) {
            return cached.levels;
        }
    }

    const data::TableFile<std::vector<data::DifficultyRow>> file =
        data::GameTables::layer(data::table_names::difficulty,
                                data::table_schemas::difficulty(), dos_table(),
                                mods);

    std::vector<Difficulty> levels;
    levels.reserve(3);
    for (int i = 0; i < 3; ++i) {
        const std::string& name = data::table_schemas::levels()[static_cast<std::size_t>(i)];
        const auto row = std::find_if(
            file.rows.begin(), file.rows.end(),
            [&name](const data::DifficultyRow& candidate) {
                return candidate.level == name;
            });
        if (row == file.rows.end()) {
            throw std::runtime_error("Difficulty table has no level " + name);
        }
        levels.push_back(Difficulty{static_cast<float>(row->enemy_fire),
                                    static_cast<float>(row->damage_to_enemy),
                                    static_cast<float>(row->damage_to_player),
                                    static_cast<float>(row->armour_regen)});
    }

    {
        std::lock_guard<std::mutex> lock(cached.mutex);
        cached.valid = true;
        cached.mods = mods;
        cached.levels = levels;
    }
    return levels;
}

Difficulty Difficulty::of(DifficultyLevel level) {
    return load(data::GameTables::mods().get())
        [static_cast<std::size_t>(level)];
}

DifficultyLevel Difficulty::level_of(const Difficulty& d) {
    if (d == of(DifficultyLevel::Low)) {
        return DifficultyLevel::Low;
    }
    if (d == of(DifficultyLevel::High)) {
        return DifficultyLevel::High;
    }
    return DifficultyLevel::Medium;
}

data::TableFile<std::vector<data::DifficultyRow>> Difficulty::dos_table() {
    data::TableFile<std::vector<data::DifficultyRow>> file;
    file.table = data::table_names::difficulty;
    file.address = "0x5c210";
    file.source = "SKYNET.EXE v1.01";
    file.tool = "Difficulty";

    for (int i = 0; i < 3; ++i) {
        const Difficulty d = dos(static_cast<DifficultyLevel>(i));
        data::DifficultyRow row;
        row.level = data::table_schemas::levels()[static_cast<std::size_t>(i)];
        row.enemy_fire = exact(d.enemy_fire);
        row.damage_to_enemy = exact(d.damage_to_enemy);
        row.damage_to_player = exact(d.damage_to_player);
        row.armour_regen = exact(d.armour_regen);
        file.rows.push_back(row);
    }
    return file;
}

}  // namespace skynet::enemies
