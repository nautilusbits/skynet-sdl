#include "support/test_support.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/core/zip.h"
#include "data/game_tables.h"
#include "data/mod_robots.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"
#include "formats/ais_data.h"

namespace skynet_tests {

using skynet::data::GameTables;
using skynet::data::ModRobots;
using skynet::data::TableSchema;
namespace table_names = skynet::data::table_names;
namespace table_schemas = skynet::data::table_schemas;
using skynet::formats::EnemyType;

namespace {

/// A throw-away folder under the system temp directory, removed when the test
/// ends.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const std::string base =
            std::filesystem::temp_directory_path().u8string();
        char suffix[128];
        std::snprintf(suffix, sizeof(suffix), "skynet-data-tests-%d-%d",
                      static_cast<int>(std::random_device{}() & 0x7fffffff),
                      counter.fetch_add(1));
        path_ = retroeng::path_join(base, suffix);
        retroeng::create_directories(path_);
    }

    ~TempDir() {
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::u8path(path_), error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::string& path() const { return path_; }

private:
    std::string path_;
};

/// Puts the mods back to none when the test ends.
class ModsGuard {
public:
    explicit ModsGuard(std::shared_ptr<retroeng::VirtualFileSystem> mods) {
        GameTables::set_mods(std::move(mods));
    }

    ~ModsGuard() {
        GameTables::set_robot_resolver(nullptr);
        GameTables::set_mods(nullptr);
    }

    ModsGuard(const ModsGuard&) = delete;
    ModsGuard& operator=(const ModsGuard&) = delete;
};

void write_text(const std::string& path, const std::string& text) {
    retroeng::FileWriter writer(path);
    writer.write(text.data(), text.size());
    writer.close();
}

/// A folder of a mod's files (paths relative to it), created under `root`.
std::string make_mod(
    const std::string& root, const std::string& name,
    const std::vector<std::pair<std::string, std::string>>& files) {
    const std::string dir = retroeng::path_join(root, name);
    retroeng::create_directories(dir);
    for (const auto& file : files) {
        const std::string path = retroeng::path_join(dir, file.first);
        retroeng::create_directories(retroeng::path_parent(path));
        write_text(path, file.second);
    }
    return dir;
}

std::shared_ptr<retroeng::VirtualFileSystem> mount_folder(
    const std::string& dir, const std::string& name, int priority = 0) {
    auto mods = std::make_shared<retroeng::VirtualFileSystem>();
    mods->mount(std::make_shared<retroeng::FolderMount>(dir), priority, name);
    return mods;
}

std::string ammo_row_json(int index, int damage) {
    return "{\"index\":" + std::to_string(index) +
           ",\"callback\":1,\"family\":\"hitscan\",\"model\":\"\",\"look\":0,"
           "\"effect\":1,\"damage\":" +
           std::to_string(damage) +
           ",\"size\":128,\"life\":60,\"fireSound\":1,\"impactSound\":-1,"
           "\"reach\":0,\"flags\":0,\"pieces\":0,\"pieceType\":0}";
}

std::string ammo_table_json(int index, int damage) {
    return "{\"rows\":[" + ammo_row_json(index, damage) + "]}";
}

void the_shipped_tables_are_embedded() {
    GameTables::set_robot_resolver(nullptr);
    GameTables::set_mods(nullptr);

    CHECK_EQ(std::string("embedded"),
             GameTables::source_of(table_names::ammo));
    CHECK(GameTables::embedded_bytes(table_names::enemy_types).has_value());
    CHECK(!GameTables::embedded_bytes(table_names::items).has_value());

    const auto ammo = GameTables::ammo();
    CHECK(ammo != nullptr);
    CHECK_EQ(std::size_t(25), ammo->size());
    const auto weapons = GameTables::weapons();
    CHECK_EQ(std::size_t(26), weapons->size());
    const auto pools = GameTables::pools();
    CHECK_EQ(std::size_t(13), pools->size());
    const auto pieces = GameTables::pieces();
    CHECK(!pieces->empty());
    const auto destruction = GameTables::destruction();
    CHECK_EQ(std::size_t(140), destruction->size());
    const auto drops = GameTables::drop_lists();
    CHECK_EQ(std::size_t(10), drops->size());
    const auto start = GameTables::start_lists();
    CHECK(!start->sky_net.empty());
    CHECK(!start->future_shock.empty());
    const auto missions = GameTables::mission_enemies();
    CHECK(!missions->sky_net.empty());

    const auto types = GameTables::enemy_types(nullptr);
    CHECK_EQ(std::size_t(171), types.size());
    CHECK_EQ(std::string("flencer"), types[0].name);
    CHECK_EQ(0, types[0].index);

    const auto locations = GameTables::locations();
    CHECK(!locations->prefix.empty());
    CHECK(!locations->rows.empty());

    const auto ais = GameTables::ais();
    CHECK(ais != nullptr);
    CHECK_EQ(types.size(), ais->types().size());
    CHECK_EQ(std::size_t(25), ais->ammo().size());
    CHECK(!ais->ops().empty());
    CHECK(!ais->anims().empty());
    CHECK_EQ(0, GameTables::family_number("hitscan"));
    CHECK_EQ(1, GameTables::family_number("gravity"));
    CHECK_EQ(2, GameTables::family_number("bolt"));
    CHECK_EQ(0, GameTables::family_number("other"));
}

void a_mod_replaces_a_row_by_its_key() {
    const TempDir root;
    const std::string dir = make_mod(
        root.path(), "mod",
        {{"tables/ammo_types.json", ammo_table_json(1, 999)}});
    const ModsGuard guard(mount_folder(dir, "mod"));

    CHECK_EQ(std::string("mod:tables/ammo_types.json"),
             GameTables::source_of(table_names::ammo));

    const auto embedded = GameTables::load(
        table_names::ammo, table_schemas::ammo(), nullptr);
    const auto rows = GameTables::ammo();
    CHECK_EQ(std::size_t(25), rows->size());
    CHECK_EQ(999, (*rows)[1].damage);
    CHECK((*rows)[0] == embedded.rows[0]);
    CHECK((*rows)[2] == embedded.rows[2]);

    // The cache follows the mods: dropping them brings the embedded row back.
    GameTables::set_mods(nullptr);
    CHECK_EQ(embedded.rows[1].damage, GameTables::ammo()->at(1).damage);
}

void a_mod_appends_a_new_key() {
    const TempDir root;
    const std::string dir = make_mod(
        root.path(), "mod",
        {{"tables/ammo_pools.json",
          "{\"rows\":[{\"index\":99,\"current\":1,\"initial\":2,\"max\":3}]}"}});
    const ModsGuard guard(mount_folder(dir, "mod"));

    const auto pools = GameTables::pools();
    CHECK_EQ(std::size_t(14), pools->size());
    CHECK_EQ(99, pools->back().index);
    CHECK_EQ(3, pools->back().max);
}

void two_mods_layer_lowest_first() {
    const TempDir root;
    const std::string low = make_mod(
        root.path(), "low",
        {{"tables/ammo_types.json", ammo_table_json(1, 111)},
         {"tables/ammo_pools.json",
          "{\"rows\":[{\"index\":0,\"current\":7,\"initial\":8,\"max\":9}]}"}});
    const std::string high = make_mod(
        root.path(), "high",
        {{"tables/ammo_types.json",
          "{\"rows\":[" + ammo_row_json(1, 222) + "," +
              ammo_row_json(2, 333) + "]}"}});

    auto mods = std::make_shared<retroeng::VirtualFileSystem>();
    mods->mount(std::make_shared<retroeng::FolderMount>(low), 0,
                std::string("low"));
    mods->mount(std::make_shared<retroeng::FolderMount>(high), 10,
                std::string("high"));
    const ModsGuard guard(mods);

    const auto ammo = GameTables::ammo();
    CHECK_EQ(222, ammo->at(1).damage);
    CHECK_EQ(333, ammo->at(2).damage);
    CHECK_EQ(std::string("high:tables/ammo_types.json"),
             GameTables::source_of(table_names::ammo));

    // Only the lower mod changes the pools: it still applies.
    CHECK_EQ(7, GameTables::pools()->at(0).current);
    CHECK_EQ(std::string("low:tables/ammo_pools.json"),
             GameTables::source_of(table_names::pools));
}

void a_broken_mod_is_reported() {
    const TempDir root;
    const std::string dir = make_mod(
        root.path(), "broken",
        {{"tables/ammo_types.json", "{\"rows\":[{\"index\":1}]}"}});
    const ModsGuard guard(mount_folder(dir, "broken"));

    try {
        GameTables::ammo();
        CHECK(false);
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        CHECK(message.find(
                  "Table ammo_types (broken:tables/ammo_types.json):") !=
              std::string::npos);
    }
}

void robots_change_and_add_types() {
    const TempDir root;
    const std::string dir = make_mod(
        root.path(), "mod",
        {{"robots/a.json", "{\"type\":0,\"hitPoints\":321}"},
         {"robots/b.json",
          "{\"type\":300,\"base\":0,\"model\":\"newbot.3d\",\"stand\":44,"
          "\"hitPoints\":55}"}});
    const auto mods = mount_folder(dir, "mod");

    const auto base =
        GameTables::load(table_names::enemy_types,
                         table_schemas::enemy_types(), nullptr)
            .rows;
    const std::vector<EnemyType> rows = GameTables::enemy_types(mods.get());
    CHECK_EQ(std::size_t(301), rows.size());
    CHECK_EQ(321, rows[0].hit_points);
    CHECK_EQ(base[0].name, rows[0].name);
    CHECK_EQ(base[0].model_file, rows[0].model_file);
    CHECK(base[0].fire == rows[0].fire);

    for (std::size_t i = base.size(); i < 300; ++i) {
        CHECK_EQ(static_cast<int>(i), rows[i].index);
        CHECK(rows[i].name.empty());
    }

    const EnemyType& added = rows[300];
    CHECK_EQ(300, added.index);
    CHECK_EQ(std::string("newbot"), added.name);
    CHECK_EQ(std::string("newbot.3d"), added.model_file);
    CHECK_EQ(55, added.hit_points);
    CHECK_EQ(std::size_t(7), added.record.size());
    CHECK_EQ(std::uint32_t(44), added.record[6]);
    CHECK_EQ(base[0].record[4], added.record[4]);
    CHECK(added.fire.has_value());
    CHECK(added.death == base[0].death);
    CHECK(added.segments == base[0].segments);

    // The AI data reads the same modified table when its mods are mounted.
    GameTables::set_mods(mods);
    const auto ais = GameTables::ais();
    CHECK_EQ(std::size_t(301), ais->types().size());
    CHECK_EQ(321, ais->types()[0].hit_points);
}

void a_duplicate_robot_type_is_refused() {
    const TempDir root;
    const std::string dir = make_mod(
        root.path(), "mod",
        {{"robots/a.json", "{\"type\":0,\"hitPoints\":300}"},
         {"robots/b.json", "{\"type\":0,\"hitPoints\":400}"}});
    const auto mods = mount_folder(dir, "mod");
    const auto base =
        GameTables::load(table_names::enemy_types,
                         table_schemas::enemy_types(), nullptr)
            .rows;
    try {
        ModRobots::apply(base, mods.get());
        CHECK(false);
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        CHECK(message.find("is taken by") != std::string::npos);
        CHECK(message.find("robots/a.json") != std::string::npos);
    }
}

void a_bad_robot_file_is_refused() {
    const TempDir root;
    const auto base =
        GameTables::load(table_names::enemy_types,
                         table_schemas::enemy_types(), nullptr)
            .rows;

    const std::string unknown = make_mod(
        root.path(), "unknown",
        {{"robots/a.json", "{\"type\":0,\"colour\":1}"}});
    try {
        ModRobots::apply(base, mount_folder(unknown, "unknown").get());
        CHECK(false);
    } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()).find(
                  "\"colour\" is not a robot key") != std::string::npos);
    }

    const std::string orphan = make_mod(root.path(), "orphan",
                                        {{"robots/a.json", "{\"type\":400}"}});
    try {
        ModRobots::apply(base, mount_folder(orphan, "orphan").get());
        CHECK(false);
    } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()).find(
                  "type 400 is new: give \"base\"") != std::string::npos);
    }
}

void the_robot_resolver_replaces_the_mods_robots() {
    const TempDir root;
    const std::string dir = make_mod(
        root.path(), "mod",
        {{"robots/a.json", "{\"type\":0,\"hitPoints\":321}"}});
    const auto mods = mount_folder(dir, "mod");
    GameTables::set_mods(mods);

    const auto base =
        GameTables::load(table_names::enemy_types,
                         table_schemas::enemy_types(), nullptr)
            .rows;
    CHECK_EQ(321, GameTables::enemy_types(GameTables::mods().get())[0]
                      .hit_points);

    GameTables::set_robot_resolver([](const std::vector<EnemyType>& table) {
        std::vector<EnemyType> rows = table;
        rows[0].hit_points = 999;
        return rows;
    });
    CHECK_EQ(999, GameTables::enemy_types(GameTables::mods().get())[0]
                      .hit_points);
    CHECK_EQ(999, GameTables::ais()->types()[0].hit_points);

    // Another virtual file system is not the mounted mods: its robot files
    // apply, not the resolver.
    const auto other = std::make_shared<retroeng::VirtualFileSystem>();
    CHECK_EQ(base[0].hit_points,
             GameTables::enemy_types(other.get())[0].hit_points);

    GameTables::set_robot_resolver(nullptr);
    CHECK_EQ(321, GameTables::ais()->types()[0].hit_points);
}

void a_zip_mod_works_the_same() {
    const TempDir root;
    const std::string path = retroeng::path_join(root.path(), "zipmod.zip");
    {
        retroeng::ZipPackWriter writer(path);
        const std::string text = ammo_table_json(1, 777);
        writer.add("tables/ammo_types.json", text.data(), text.size());
        writer.commit();
    }

    auto mods = std::make_shared<retroeng::VirtualFileSystem>();
    mods->mount(std::make_shared<retroeng::ZipMount>(path), 0,
                std::string("zipmod"));
    const ModsGuard guard(mods);

    CHECK_EQ(777, GameTables::ammo()->at(1).damage);
    CHECK_EQ(std::string("zipmod:tables/ammo_types.json"),
             GameTables::source_of(table_names::ammo));
}

}  // namespace

TEST_SUITE("game_tables") {

TEST_CASE("game_tables: all") {
    GameTables::set_robot_resolver(nullptr);
    GameTables::set_mods(nullptr);
    the_shipped_tables_are_embedded();
    a_mod_replaces_a_row_by_its_key();
    a_mod_appends_a_new_key();
    two_mods_layer_lowest_first();
    a_broken_mod_is_reported();
    robots_change_and_add_types();
    a_duplicate_robot_type_is_refused();
    a_bad_robot_file_is_refused();
    the_robot_resolver_replaces_the_mods_robots();
    a_zip_mod_works_the_same();
}

}  // TEST_SUITE

}  // namespace skynet_tests
