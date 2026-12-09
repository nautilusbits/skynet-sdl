#include "editor/table_hints.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "data/game_tables.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "audio/sound_ids.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/enemies/difficulty.h"
#include "render/enhanced/effect_table.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::editor {
namespace {

using Hints = std::map<std::string, GridColumn, std::less<>>;

std::string lower_ascii(std::string_view text) {
    std::string lower(text);
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lower;
}

bool ends_with_ignore_case(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           lower_ascii(text.substr(text.size() - suffix.size())) ==
               lower_ascii(suffix);
}

std::string index_label(int index, std::string_view rest) {
    std::string label = std::to_string(index);
    label += " ";
    label += rest;
    return label;
}

}  // namespace

std::vector<std::string> TableHints::model_files(
    const formats::GameData& data) {
    static constexpr std::array<const char*, 2> archives = {"MDMDOBJS.BSA",
                                                            "MDMDENMS.BSA"};
    static constexpr std::string_view extension = ".3D";

    std::vector<std::string> files;
    std::unordered_set<std::string> seen;
    for (const char* archive : archives) {
        if (!data.exists(archive)) {
            continue;
        }
        const std::unique_ptr<formats::BsaArchive> opened =
            data.open_archive(archive);
        if (!opened) {
            continue;
        }

        std::vector<std::string> names;
        for (const formats::BsaEntry& entry : opened->entries()) {
            if (ends_with_ignore_case(entry.name, extension)) {
                names.push_back(entry.name);
            }
        }
        // StringComparer.Ordinal.
        std::sort(names.begin(), names.end(), std::less<std::string>());

        for (const std::string& name : names) {
            const std::string id = name.substr(0, name.size() - 3);
            const std::string file = id + std::string(extension);
            if (seen.insert(lower_ascii(file)).second) {
                files.push_back(file);
            }
        }
    }
    return files;
}

std::vector<std::string> TableHints::sound_names() {
    const std::array<std::string_view, 126>& names =
        audio::SoundIds::names();
    std::vector<std::string> sounds;
    sounds.reserve(names.size());
    for (std::string_view name : names) {
        sounds.emplace_back(name);
    }
    return sounds;
}

std::vector<GridChoice> TableHints::sound_choices(
    const std::vector<std::string>& sounds) {
    std::vector<GridChoice> choices;
    choices.reserve(sounds.size() + 1);
    choices.push_back(GridChoice{-1LL, "-1 none"});
    for (std::size_t i = 0; i < sounds.size(); ++i) {
        choices.push_back(GridChoice{
            static_cast<long long>(i),
            std::to_string(i) + " " + sounds[i]});
    }
    return choices;
}

std::vector<std::unique_ptr<TableSource>> TableHints::sources(
    const std::vector<std::string>& models,
    const std::vector<std::string>& sounds,
    std::unique_ptr<TableSource> robots,
    std::unique_ptr<TableSource> sprite_models) {
    const std::vector<GridChoice> sound = sound_choices(sounds);

    std::vector<GridChoice> ammo;
    if (const auto rows = data::GameTables::ammo()) {
        ammo.reserve(rows->size());
        for (const data::AmmoRow& row : *rows) {
            ammo.push_back(GridChoice{
                static_cast<long long>(row.index),
                index_label(row.index, row.family + " " +
                                           std::to_string(row.damage))});
        }
    }

    std::vector<GridChoice> pools;
    pools.push_back(GridChoice{-1LL, "-1 none"});
    if (const auto rows = data::GameTables::pools()) {
        pools.reserve(rows->size() + 1);
        for (const data::PoolRow& row : *rows) {
            pools.push_back(GridChoice{
                static_cast<long long>(row.index),
                index_label(row.index, "max " + std::to_string(row.max))});
        }
    }

    std::vector<GridChoice> weapons;
    weapons.push_back(GridChoice{-1LL, "-1 none"});
    const std::array<const char*, weapons::WeaponTable::weapon_count>&
        weapon_names = weapons::WeaponTable::names();
    weapons.reserve(weapon_names.size() + 1);
    for (std::size_t i = 0; i < weapon_names.size(); ++i) {
        weapons.push_back(GridChoice{
            static_cast<long long>(i),
            std::to_string(i) + " " + weapon_names[i]});
    }
    // The weapon row's index column offers the weapon names, not "-1 none".
    std::vector<GridChoice> weapon_indices(weapons.begin() + 1,
                                           weapons.end());

    std::vector<GridChoice> families;
    for (const char* family : {"hitscan", "gravity", "bolt"}) {
        families.push_back(GridChoice{std::string(family), family});
    }

    std::vector<GridChoice> model_names;
    model_names.push_back(GridChoice{std::string(), "(none)"});
    model_names.reserve(models.size() + 1);
    for (const std::string& model : models) {
        model_names.push_back(GridChoice{model, model});
    }

    const auto sound_column = [&sound](const char* key) {
        return GridColumn(key, CellKind::Choice, sound);
    };

    Hints weapon_hints;
    weapon_hints.emplace("index", GridColumn("index", CellKind::Int,
                                             weapon_indices, true));
    weapon_hints.emplace("ammo", GridColumn("ammo", CellKind::Choice, ammo));
    weapon_hints.emplace("pool", GridColumn("pool", CellKind::Choice, pools));
    weapon_hints.emplace("fireSound", sound_column("fireSound"));
    weapon_hints.emplace("selectSound", sound_column("selectSound"));
    weapon_hints.emplace("drySound", sound_column("drySound"));

    Hints ammo_hints;
    ammo_hints.emplace("family", GridColumn("family", CellKind::Choice,
                                            families));
    ammo_hints.emplace("model", GridColumn("model", CellKind::Choice,
                                           model_names));
    ammo_hints.emplace("fireSound", sound_column("fireSound"));
    ammo_hints.emplace("impactSound", sound_column("impactSound"));

    Hints item_hints;
    item_hints.emplace("pool", GridColumn("pool", CellKind::Choice, pools));
    item_hints.emplace("weapon",
                       GridColumn("weapon", CellKind::Choice, weapons));

    Hints difficulty_hints;
    difficulty_hints.emplace("level", GridColumn("level", CellKind::Text,
                                                 {}, true));
    for (const char* key :
         {"enemyFire", "damageToEnemy", "damageToPlayer", "armourRegen"}) {
        difficulty_hints.emplace(key, GridColumn(key, CellKind::Float));
    }

    Hints effect_hints;
    effect_hints.emplace("effect", GridColumn("effect", CellKind::Text, {},
                                              true));
    effect_hints.emplace(enhanced::EffectTable::low,
                         GridColumn(enhanced::EffectTable::low,
                                    CellKind::Int));
    effect_hints.emplace(enhanced::EffectTable::high,
                         GridColumn(enhanced::EffectTable::high,
                                    CellKind::Int));
    for (const char* key :
         {enhanced::EffectTable::life,
          enhanced::EffectTable::size,
          enhanced::EffectTable::speed,
          enhanced::EffectTable::rise,
          enhanced::EffectTable::spread,
          enhanced::EffectTable::gravity,
          enhanced::EffectTable::intensity,
          enhanced::EffectTable::flicker,
          enhanced::EffectTable::r,
          enhanced::EffectTable::g,
          enhanced::EffectTable::b}) {
        effect_hints.emplace(key, GridColumn(key, CellKind::Float));
    }

    std::vector<std::unique_ptr<TableSource>> list;
    list.push_back(std::make_unique<JsonTableSource<data::WeaponRow>>(
        data::table_names::weapons, data::table_schemas::weapons(),
        [](retroeng::VirtualFileSystem* mods) {
            return data::GameTables::load(data::table_names::weapons,
                                          data::table_schemas::weapons(),
                                          mods);
        },
        std::move(weapon_hints)));

    list.push_back(std::make_unique<JsonTableSource<data::AmmoRow>>(
        data::table_names::ammo, data::table_schemas::ammo(),
        [](retroeng::VirtualFileSystem* mods) {
            return data::GameTables::load(data::table_names::ammo,
                                          data::table_schemas::ammo(), mods);
        },
        std::move(ammo_hints)));

    list.push_back(std::make_unique<JsonTableSource<data::PoolRow>>(
        data::table_names::pools, data::table_schemas::pools(),
        [](retroeng::VirtualFileSystem* mods) {
            return data::GameTables::load(data::table_names::pools,
                                          data::table_schemas::pools(), mods);
        }));

    list.push_back(std::make_unique<JsonTableSource<data::PieceRow>>(
        data::table_names::pieces, data::table_schemas::pieces(),
        [](retroeng::VirtualFileSystem* mods) {
            return data::GameTables::load(data::table_names::pieces,
                                          data::table_schemas::pieces(),
                                          mods);
        }));

    list.push_back(std::make_unique<JsonTableSource<data::ItemRow>>(
        data::table_names::items, data::table_schemas::items(),
        [](retroeng::VirtualFileSystem* mods) {
            return data::GameTables::layer(
                data::table_names::items, data::table_schemas::items(),
                campaign::PickupTable::dos_table(), mods);
        },
        std::move(item_hints)));

    list.push_back(
        std::make_unique<JsonTableSource<data::DifficultyRow>>(
            data::table_names::difficulty,
            data::table_schemas::difficulty(),
            [](retroeng::VirtualFileSystem* mods) {
                return data::GameTables::layer(
                    data::table_names::difficulty,
                    data::table_schemas::difficulty(),
                    enemies::Difficulty::dos_table(), mods);
            },
            std::move(difficulty_hints)));

    if (robots) {
        list.push_back(std::move(robots));
    }
    if (sprite_models) {
        list.push_back(std::move(sprite_models));
    }

    list.push_back(std::make_unique<JsonTableSource<data::EffectRow>>(
        data::table_names::effects, data::table_schemas::effects(),
        [](retroeng::VirtualFileSystem* mods) {
            return data::GameTables::layer(
                data::table_names::effects, data::table_schemas::effects(),
                enhanced::EffectTable::base(), mods);
        },
        std::move(effect_hints)));

    return list;
}

}  // namespace skynet::editor
