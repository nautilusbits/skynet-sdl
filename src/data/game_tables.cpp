#include "data/game_tables.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "data/embedded_materials.h"
#include "data/embedded_tables.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/core/vfs_path.h"
#include "data/mod_robots.h"

namespace skynet::data {

namespace {

/// The cache key of Ais, which is not a table file.
constexpr const char* ais_key = "ais";

bool ends_with(std::string_view text, std::string_view suffix) {
    if (text.size() < suffix.size()) {
        return false;
    }
    return text.substr(text.size() - suffix.size()) == suffix;
}

}  // namespace

std::mutex& GameTables::source_mutex() {
    static std::mutex mutex;
    return mutex;
}

std::shared_ptr<GameTables::Source>& GameTables::source_ref() {
    static std::shared_ptr<Source> current = std::make_shared<Source>();
    return current;
}

GameTables::RobotResolver& GameTables::robot_ref() {
    static RobotResolver resolver;
    return resolver;
}

std::shared_ptr<GameTables::Source> GameTables::source() {
    std::lock_guard<std::mutex> lock(source_mutex());
    return source_ref();
}

void GameTables::set_mods(
    std::shared_ptr<retroeng::VirtualFileSystem> mods) {
    std::shared_ptr<Source> next = std::make_shared<Source>();
    next->mods = std::move(mods);
    std::lock_guard<std::mutex> lock(source_mutex());
    source_ref() = std::move(next);
}

std::shared_ptr<retroeng::VirtualFileSystem> GameTables::mods() {
    std::lock_guard<std::mutex> lock(source_mutex());
    return source_ref()->mods;
}

void GameTables::set_robot_resolver(RobotResolver resolver) {
    std::lock_guard<std::mutex> lock(source_mutex());
    robot_ref() = std::move(resolver);
    std::shared_ptr<Source> next = std::make_shared<Source>();
    next->mods = source_ref()->mods;
    source_ref() = std::move(next);
}

GameTables::RobotResolver GameTables::robot_resolver() {
    std::lock_guard<std::mutex> lock(source_mutex());
    return robot_ref();
}

std::string GameTables::path_of(std::string_view name) {
    return "tables/" + std::string(name) + ".json";
}

std::optional<std::vector<std::uint8_t>> GameTables::embedded_bytes(
    std::string_view name) {
    const std::string_view text = embedded_table_text(name);
    if (text.empty()) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

std::optional<std::vector<std::uint8_t>> GameTables::material_bytes(
    formats::GameKind game) {
    const char* name = nullptr;
    switch (game) {
        case formats::GameKind::SkyNet:
            name = "skynet";
            break;
        case formats::GameKind::FutureShock:
            name = "futureshock";
            break;
        case formats::GameKind::None:
            return std::nullopt;
    }
    const std::string_view text = embedded_material_text(name);
    if (text.empty()) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

std::vector<GameTables::ModFile> GameTables::mod_files(
    std::string_view name, const retroeng::VirtualFileSystem* mods) {
    std::vector<ModFile> files;
    if (mods == nullptr) {
        return files;
    }
    const std::string path = retroeng::vfs_path::normalize(path_of(name));
    for (const std::shared_ptr<retroeng::VfsMountInfo>& mount : mods->mounts()) {
        std::optional<std::vector<std::uint8_t>> bytes =
            mount->mount->try_read_all_bytes(path);
        if (bytes) {
            files.push_back({mount->name + ":" + path, std::move(*bytes)});
        }
    }
    return files;
}

std::string GameTables::source_of(std::string_view name) {
    const std::vector<ModFile> files = mod_files(name, mods().get());
    return files.empty() ? "embedded" : files.front().label;
}

std::vector<formats::EnemyType> GameTables::robots(
    const std::vector<formats::EnemyType>& table,
    retroeng::VirtualFileSystem* mods) {
    const RobotResolver resolver = robot_resolver();
    if (resolver && mods == GameTables::mods().get()) {
        return resolver(table);
    }
    return ModRobots::apply(table, mods);
}

std::vector<formats::EnemyType> GameTables::enemy_types(
    retroeng::VirtualFileSystem* mods) {
    return robots(load(table_names::enemy_types, table_schemas::enemy_types(),
                       mods)
                      .rows,
                  mods);
}

int GameTables::family_number(std::string_view family) {
    if (family == "gravity") {
        return 1;
    }
    if (family == "bolt") {
        return 2;
    }
    return 0;
}

std::shared_ptr<const std::vector<AmmoRow>> GameTables::ammo() {
    return get<std::vector<AmmoRow>>(
        table_names::ammo, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const std::vector<AmmoRow>>(
                load(table_names::ammo, table_schemas::ammo(), mods).rows);
        });
}

std::shared_ptr<const std::vector<WeaponRow>> GameTables::weapons() {
    return get<std::vector<WeaponRow>>(
        table_names::weapons, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const std::vector<WeaponRow>>(
                load(table_names::weapons, table_schemas::weapons(), mods).rows);
        });
}

std::shared_ptr<const std::vector<PoolRow>> GameTables::pools() {
    return get<std::vector<PoolRow>>(
        table_names::pools, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const std::vector<PoolRow>>(
                load(table_names::pools, table_schemas::pools(), mods).rows);
        });
}

std::shared_ptr<const StartLists> GameTables::start_lists() {
    return get<StartLists>(
        table_names::start_lists, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const StartLists>(
                load(table_names::start_lists, table_schemas::start_lists(),
                     mods)
                    .rows);
        });
}

std::shared_ptr<const std::vector<PieceRow>> GameTables::pieces() {
    return get<std::vector<PieceRow>>(
        table_names::pieces, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const std::vector<PieceRow>>(
                load(table_names::pieces, table_schemas::pieces(), mods).rows);
        });
}

std::shared_ptr<const std::vector<DestructionRow>> GameTables::destruction() {
    return get<std::vector<DestructionRow>>(
        table_names::destruction, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const std::vector<DestructionRow>>(
                load(table_names::destruction, table_schemas::destruction(),
                     mods)
                    .rows);
        });
}

std::shared_ptr<const std::vector<DropListRow>> GameTables::drop_lists() {
    return get<std::vector<DropListRow>>(
        table_names::drop_lists, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const std::vector<DropListRow>>(
                load(table_names::drop_lists, table_schemas::drop_lists(), mods)
                    .rows);
        });
}

std::shared_ptr<const LocationTable> GameTables::locations() {
    return get<LocationTable>(
        table_names::locations, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const LocationTable>(
                load(table_names::locations, table_schemas::locations(), mods)
                    .rows);
        });
}

std::shared_ptr<const MissionEnemies> GameTables::mission_enemies() {
    return get<MissionEnemies>(
        table_names::mission_enemies, [](retroeng::VirtualFileSystem* mods) {
            return std::make_shared<const MissionEnemies>(
                load(table_names::mission_enemies,
                     table_schemas::mission_enemies(), mods)
                    .rows);
        });
}

std::shared_ptr<const formats::AisData> GameTables::ais() {
    return get<formats::AisData>(
        ais_key, [](retroeng::VirtualFileSystem* mods) {
            const TableFile<std::vector<formats::EnemyType>> types =
                load(table_names::enemy_types, table_schemas::enemy_types(),
                     mods);
            std::vector<formats::EnemyType> rows = robots(types.rows, mods);
            std::vector<formats::AisOp> ops =
                load(table_names::ais_ops, table_schemas::ais_ops(), mods).rows;
            std::vector<formats::AisAnimBlock> anims =
                load(table_names::ais_anims, table_schemas::ais_anims(), mods)
                    .rows;

            std::vector<formats::AmmoType> ammo_types;
            const std::vector<AmmoRow>& ammo_rows = *ammo();
            ammo_types.reserve(ammo_rows.size());
            for (const AmmoRow& row : ammo_rows) {
                formats::AmmoType type;
                type.index = row.index;
                type.callback = row.callback;
                type.family = family_number(row.family);
                type.model = row.model;
                type.impact_bank = row.effect > 0 ? row.effect >> 7 : 0;
                type.damage = row.damage;
                type.blast_radius = row.size;
                type.life_ticks = row.life;
                type.fire_sound = row.fire_sound;
                type.impact_sound = row.impact_sound;
                ammo_types.push_back(std::move(type));
            }

            const formats::AisData::Build& build =
                ends_with(types.source, "v1.00") ? formats::AisData::v100()
                                                 : formats::AisData::v101();
            return std::make_shared<const formats::AisData>(
                build, std::move(rows), std::move(ammo_types), std::move(ops),
                std::move(anims));
        });
}

}  // namespace skynet::data
