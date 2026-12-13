#include "support/test_support.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/core/loop.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/platform/action_set.h"
#include "retroeng/platform/input.h"
#include "app/world_gate.h"
#include "audio/player_sounds.h"
#include "data/game_tables.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/campaign/play_script.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/player/player_start.h"
#include "gameplay/vehicles/vehicle_guns.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/inventory.h"
#include "world/behaviour/act_rules.h"

namespace skynet_tests {

using skynet::formats::GameData;
using skynet::campaign::CampaignControls;
using skynet::campaign::GameSession;
using skynet::campaign::PickupItem;
using skynet::campaign::PickupTable;
using skynet::campaign::PlayScript;
using skynet::campaign::SaveFile;
using skynet::campaign::SaveGame;
using skynet::missions::PlayerMode;
using skynet::campaign::SavedVehicle;
using skynet::campaign::SessionPhase;
using skynet::hud::HudState;
using skynet::hud::HudVehicle;
using skynet::vehicles::VehicleGuns;
using skynet::missions::VehicleMode;
using skynet::missions::VehicleModes;
using skynet::vehicles::VehicleRig;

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
        std::snprintf(suffix, sizeof(suffix), "skynet-campaign-tests-%d-%d",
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
        skynet::data::GameTables::set_mods(std::move(mods));
    }

    ~ModsGuard() { skynet::data::GameTables::set_mods(nullptr); }

    ModsGuard(const ModsGuard&) = delete;
    ModsGuard& operator=(const ModsGuard&) = delete;
};

/// A mod folder holding tables/items.json with `rows`.
std::string make_items_mod(const std::string& root, const std::string& name,
                           const std::string& rows) {
    const std::string dir = retroeng::path_join(root, name);
    const std::string tables = retroeng::path_join(dir, "tables");
    retroeng::create_directories(tables);
    const std::string path = retroeng::path_join(tables, "items.json");
    const std::string text = "{\"rows\":[" + rows + "]}";
    retroeng::FileWriter writer(path);
    writer.write(text.data(), text.size());
    writer.close();
    return dir;
}

std::shared_ptr<retroeng::VirtualFileSystem> mount_folder(
    const std::string& dir, const std::string& name) {
    auto mods = std::make_shared<retroeng::VirtualFileSystem>();
    mods->mount(std::make_shared<retroeng::FolderMount>(dir), 0, name);
    return mods;
}

void the_dos_items() {
    CHECK_EQ(80.0f, PickupTable::grab_across);
    CHECK_EQ(160.0f, PickupTable::grab_vertical);
    CHECK_EQ(10, PickupTable::sound);

    const std::map<int, PickupItem>& items = PickupTable::dos();
    CHECK_EQ(std::size_t{34}, items.size());

    CHECK(items.at(25600) == (PickupItem{0, 100, 0, 0, 3, "Str_50cal"}));
    CHECK(items.at(25603) == (PickupItem{8, 1, 0, 0, -1, "Str_Canister"}));
    CHECK(items.at(25733) == (PickupItem{3, 2, 0, 0, 6, "Str_RLaunch"}));
    CHECK(items.at(27395) == (PickupItem{-1, 0, 0, 32768, -1, "Str_Armor4"}));
    CHECK(items.at(27402) == (PickupItem{-1, 0, 5, 0, -1, "Str_Health1"}));
    CHECK(items.at(27406) == (PickupItem{4, 25, 0, 0, -1, "Str_EnergyB"}));
    CHECK(items.find(25610) == items.end());

    // A pickup that only gives ammo grants no weapon.
    CHECK_EQ(-1, items.at(25735).weapon);
    CHECK_EQ(25, items.at(25735).amount);
}

void the_dos_table() {
    const skynet::data::TableFile<std::vector<skynet::data::ItemRow>> file =
        PickupTable::dos_table();
    CHECK_EQ(std::string(skynet::data::table_names::items), file.table);
    CHECK_EQ(std::string("0x35800"), file.address);
    CHECK_EQ(std::string("SKYNET.EXE v1.00"), file.source);
    CHECK_EQ(std::string(), file.source_md5);
    CHECK_EQ(std::string("PickupTable"), file.tool);
    CHECK_EQ(std::size_t{34}, file.rows.size());
    CHECK_EQ(25600, file.rows.front().sprite);
    CHECK_EQ(27406, file.rows.back().sprite);
    CHECK_EQ(std::string("Str_EnergyB"), file.rows.back().message);
}

void no_mods_is_the_dos_table() {
    skynet::data::GameTables::set_mods(nullptr);
    CHECK(PickupTable::load(nullptr) == PickupTable::dos());
    CHECK(*PickupTable::items() == PickupTable::dos());
}

void a_mod_changes_an_item_by_sprite() {
    const TempDir root;
    const std::string dir = make_items_mod(
        root.path(), "mod",
        "{\"sprite\":25600,\"pool\":9,\"amount\":7,\"heal\":0,\"armour\":0,"
        "\"weapon\":-1,\"message\":\"Str_Test\"}");
    const ModsGuard guard(mount_folder(dir, "mod"));

    const std::map<int, PickupItem>& items = *PickupTable::items();
    CHECK_EQ(std::size_t{34}, items.size());
    CHECK(items.at(25600) == (PickupItem{9, 7, 0, 0, -1, "Str_Test"}));
    CHECK(items.at(25601) == PickupTable::dos().at(25601));

    // The cache follows the mods: dropping them brings the DOS row back.
    skynet::data::GameTables::set_mods(nullptr);
    CHECK(PickupTable::items()->at(25600) == PickupTable::dos().at(25600));
}

void a_row_that_is_not_an_item_throws() {
    const TempDir root;
    const std::string dir = make_items_mod(
        root.path(), "mod",
        "{\"sprite\":12345,\"pool\":0,\"amount\":1,\"heal\":0,\"armour\":0,"
        "\"weapon\":-1,\"message\":\"Str_Test\"}");
    const auto mods = mount_folder(dir, "mod");

    CHECK_THROWS(PickupTable::load(mods.get()));

    const ModsGuard guard(mods);
    CHECK_THROWS(PickupTable::items());
}

void controls_bind_the_campaign_actions() {
    const CampaignControls controls = CampaignControls::create();
    CHECK_EQ(0, controls.forward);
    CHECK_EQ(1, controls.back);
    CHECK_EQ(2, controls.left);
    CHECK_EQ(3, controls.right);
    CHECK_EQ(4, controls.run);
    CHECK_EQ(5, controls.jump);
    CHECK_EQ(6, controls.crouch);
    CHECK_EQ(7, controls.turn_left);
    CHECK_EQ(8, controls.turn_right);
    CHECK_EQ(9, controls.look_up);
    CHECK_EQ(10, controls.look_down);
    CHECK_EQ(11, controls.slide);
    CHECK_EQ(12, controls.use);
    CHECK_EQ(13, controls.fire);
    CHECK_EQ(14, controls.throw_item);
    CHECK_EQ(15, controls.weapon_keys[0]);
    // Keys 1-7 only (#44): DOS gives 8-0 no weapon group.
    CHECK_EQ(21, controls.weapon_keys[6]);
    CHECK_EQ(22, controls.previous_weapon);
    CHECK_EQ(23, controls.next_weapon);
    CHECK_EQ(24, controls.thrown_keys[0]);
    CHECK_EQ(28, controls.thrown_keys[4]);
    CHECK_EQ(29, controls.noclip);
    CHECK_EQ(30, controls.quick_save);
    CHECK_EQ(31, controls.quick_load);
    CHECK_EQ(32, controls.confirm);
    CHECK_EQ(33, controls.pause);

    // The automap's actions come after, then the touch screen's ITEM.
    CHECK_EQ(34, controls.automap);
    CHECK_EQ(35, controls.automap_moves.turn_left);
    CHECK_EQ(40, controls.automap_moves.zoom_out);
    CHECK_EQ(41, controls.next_thrown);

    const std::vector<std::string> names = controls.names();
    CHECK_EQ(std::size_t{42}, names.size());
    CHECK_EQ(std::string("Forward"), names[0]);
    CHECK_EQ(std::string("Weapon 7"), names[21]);
    CHECK_EQ(std::string("Noclip"), names[29]);
    CHECK_EQ(std::string("Menu"), names[33]);
    CHECK_EQ(std::string("Automap"), names[34]);
    CHECK_EQ(std::string("Automap zoom out"), names[40]);
    CHECK_EQ(std::string("Next thrown item"), names[41]);
    CHECK(controls.actions.tap == controls.fire);
    CHECK(controls.actions.pause == controls.pause);
    CHECK_EQ(std::size_t{7}, controls.actions.touch().size());
    CHECK(controls.player.forward == controls.forward);
    CHECK(controls.player.slide == controls.slide);
}

void controls_read_the_weapon_keys() {
    const CampaignControls controls = CampaignControls::create();
    retroeng::TickInput tick;
    tick.down = retroeng::TickInput::bit(controls.fire) |
                retroeng::TickInput::bit(controls.run);
    tick.pressed =
        retroeng::TickInput::bit(controls.weapon_keys[3]) |
        retroeng::TickInput::bit(controls.thrown_keys[1]) |
        retroeng::TickInput::bit(controls.next_weapon);

    const skynet::weapons::WeaponInput input =
        controls.weapon_input(tick);
    CHECK(input.fire);
    CHECK(!input.throw_item);
    CHECK(input.run);
    CHECK_EQ(3, input.group);
    CHECK_EQ(skynet::weapons::Inventory::throw_keys[1],
             input.select_thrown);
    CHECK_EQ(1, input.cycle);

    // A press counts even when the key was let go before the tick.
    retroeng::TickInput click;
    click.pressed = retroeng::TickInput::bit(controls.fire);
    CHECK(controls.weapon_input(click).fire);

    retroeng::TickInput back;
    back.pressed = retroeng::TickInput::bit(controls.previous_weapon);
    CHECK_EQ(-1, controls.weapon_input(back).cycle);
}

void play_script_parses_steps() {
    const PlayScript script = PlayScript::parse(
        {"# the route", "", "  mission 1   # the first", "wait 2",
         "goto 10,20,30 90"});
    CHECK_EQ(3, script.steps());
}

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (skipped otherwise).
/// The 0xEF gate whose chain reaches doorway `exit`, -1 none: DOS takes a
/// doorway only on its chain's rise (v1.01 0x138081, dispatch 0x139e98).
int gate_of(const skynet::formats::MapFile& map, int exit) {
    constexpr int longest_chain = 8;
    for (const skynet::formats::MapEntity& e : map.entities()) {
        if (e.act_type != skynet::behaviour::ActRules::prox_gate) {
            continue;
        }
        int at = e.link_next;
        for (int i = 0; i < longest_chain && at > 0; ++i) {
            if (at == exit) {
                return e.file_offset;
            }
            const skynet::formats::MapEntity* next = map.try_get_entity_at(at);
            at = next != nullptr ? next->link_next : 0;
        }
    }
    return -1;
}

std::string real_data_folder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
    return dir;
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
#endif
}

/// A mission starts, ticks and saves; the save loads back where it was.
void real_session_tests() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }

    session.soldier().god = true;
    session.start_mission(*mission);
    CHECK(session.mission().has_value());
    CHECK_EQ(1, session.mission()->number);
    CHECK(session.phase() == SessionPhase::Playing);
    CHECK(session.map_file() != nullptr);
    CHECK(session.map_number() != 0);
    CHECK_EQ(1, session.maps_entered());
    CHECK(session.progress().left() > 0);

    const CampaignControls controls = CampaignControls::create();
    for (int i = 0; i < 60; ++i) {
        controls.tick(session, retroeng::TickInput{});
    }
    CHECK(session.soldier().alive());
    CHECK(session.clock() > 0.0f);

    if (!session.can_save()) {
        return;
    }
    const SaveGame saved = session.capture(
        skynet::campaign::unix_epoch_ticks + 1234567890LL);
    CHECK_EQ(1, saved.mission);
    CHECK_EQ(session.map_number(), saved.map);

    const std::vector<std::uint8_t> bytes = SaveFile::write(saved);
    const SaveGame back = SaveFile::read(bytes);
    CHECK(back == saved);

    GameSession loaded(*data);
    loaded.load(back);
    CHECK(loaded.mission().has_value());
    CHECK_EQ(saved.mission, loaded.mission()->number);
    CHECK_EQ(saved.map, loaded.map_number());
    CHECK(loaded.phase() == SessionPhase::Playing);
    CHECK(loaded.player().position == session.player().position);
    CHECK_EQ(saved.health, loaded.soldier().health);
    CHECK_EQ(saved.armour, loaded.soldier().armour);
    CHECK_EQ(session.progress().left(), loaded.progress().left());
    CHECK(loaded.map_file() != nullptr);
}

/// The rig boards the jeep and the HK, fills the HUD and survives a save.
void a_vehicle_rig_boards_and_saves() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }
    session.soldier().god = true;
    session.start_mission(*mission);

    VehicleRig rig(session);
    CHECK(session.ride() == &rig);
    rig.map_entered();

    rig.board(VehicleMode::Jeep);
    CHECK(rig.riding());
    CHECK(rig.mode() == VehicleMode::Jeep);
    CHECK(rig.guns() != nullptr);
    CHECK(session.weapons().mount == rig.guns());
    CHECK(session.weapons().player == &rig.hull());
    CHECK_EQ(VehicleGuns::gun_of(VehicleMode::Jeep), rig.guns()->gun());
    CHECK_EQ(rig.hull().max_points(), rig.hull().points);

    const HudState state = rig.hud(HudState::empty());
    CHECK(state.vehicle == HudVehicle::Jeep);
    CHECK_EQ(24, state.primary_record);
    CHECK_EQ(25, state.secondary_record);
    CHECK_EQ(1.0f, state.armour);

    const std::optional<SavedVehicle> saved = rig.save();
    CHECK(saved.has_value());
    if (saved) {
        CHECK(saved->mode == PlayerMode::Jeep);
        CHECK_EQ(rig.hull().max_points(), saved->hull);
    }

    rig.board(VehicleMode::Foot);
    CHECK(!rig.riding());
    CHECK(rig.guns() == nullptr);
    CHECK(session.weapons().mount == nullptr);
    CHECK(!rig.save().has_value());

    SavedVehicle restored;
    restored.mode = PlayerMode::Hk;
    restored.hull = 500.0f;
    restored.speed = 120.0f;
    restored.car_yaw = 1.0f;
    restored.aim_yaw = 0.5f;
    restored.aim_pitch = 0.25f;
    restored.energy = 700;
    restored.altitude = 300.0f;
    rig.restore(restored);
    CHECK(rig.mode() == VehicleMode::Hk);
    CHECK(rig.guns() != nullptr);
    CHECK_EQ(500.0f, rig.hull().points);
    CHECK_EQ(700,
             session.weapons().inventory().pool(VehicleGuns::energy_pool));
    CHECK_EQ(300.0f, session.player().position.y);
    CHECK_EQ(120.0f, rig.controller().speed);
}

/// A script drives the session through its tick.
void a_play_script_runs() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    GameSession session(*data);
    if (!session.table().by_number(1)) {
        return;
    }

    const PlayScript script = PlayScript::parse(
        {"# a scripted start", "mission 1", "expect mission 1",
         "expect alive yes", "wait 0.25", "expect phase playing"});
    const std::vector<std::string> script_failures = script.run(session, {});
    for (const std::string& failure : script_failures) {
        std::fprintf(stderr, "  play script: %s\n", failure.c_str());
    }
    CHECK(script_failures.empty());
    CHECK(session.phase() == SessionPhase::Playing);
}

}  // namespace

/// A map change tells the host before the left map's robots go, so a frame
/// still drawing them on the frame-build thread is waited for (the owner's
/// MAP.216 -> MAP.214 crash: the build read freed robots).
void a_map_change_warns_before_the_robots_go() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }

    session.start_mission(*mission);
    const skynet::enemies::Robots* left = session.robots();
    CHECK(left != nullptr);
    int calls = 0;
    bool robots_alive = false;
    session.before_change = [&] {
        ++calls;
        robots_alive = session.robots() == left;
    };
    CHECK(session.enter_map(214, 0));
    CHECK(calls >= 1);
    CHECK(robots_alive);
}

/// A "back" exit returns to the map before (the owner: MAP.213's way back
/// to MAP.217 put him on MAP.213 again). enter() took the target by
/// reference to previous_, which it overwrote with the map being left.
/// Every way the session drops the map's robots (a restart, another mission,
/// a jump, a deathmatch, a load) tells the host first, while they are still
/// alive: a frame on the frame-build thread may still draw them (C#'s GC kept
/// them alive).
void every_robot_drop_warns_first() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }

    // Starts the mission, runs `drop`, and checks the first warning came
    // while the robots were the mission's.
    const auto warned_first = [&](const char* what,
                                  const std::function<void()>& drop) {
        session.before_change = nullptr;
        session.start_mission(*mission);
        const skynet::enemies::Robots* left = session.robots();
        CHECK(left != nullptr);
        int calls = 0;
        bool alive = false;
        session.before_change = [&] {
            if (calls++ == 0) {
                alive = session.robots() == left;
            }
        };
        drop();
        session.before_change = nullptr;
        if (calls == 0 || !alive) {
            std::printf("  %s dropped the robots unwarned\n", what);
        }
        CHECK(calls >= 1);
        CHECK(alive);
    };

    warned_first("restart_mission", [&] { session.restart_mission(); });
    warned_first("start_mission", [&] { session.start_mission(*mission); });
    warned_first("start_at", [&] { session.start_at(214); });
    warned_first("start_deathmatch", [&] { session.start_deathmatch(214); });

    session.start_mission(*mission);
    CHECK(session.can_save());
    const SaveGame save = session.capture();
    warned_first("load", [&] { session.load(save); });
}

/// The host's gate behind before_change (AppHost::change_world): each way the
/// session replaces its map or robots drains while they are alive, then
/// moves the map's epoch, so a frame caught before no longer matches.
void every_change_drains_then_moves_the_map_epoch() {
    using skynet::app::WorldChange;
    using skynet::app::WorldEpochs;
    using skynet::app::WorldGate;

    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }

    const skynet::enemies::Robots* left = nullptr;
    int drains = 0;
    bool alive = false;
    WorldGate gate([&] {
        if (drains++ == 0) {
            alive = session.robots() == left;
        }
    });
    const auto drains_first = [&](const char* what,
                                  const std::function<void()>& change) {
        session.before_change = nullptr;
        session.start_mission(*mission);
        left = session.robots();
        drains = 0;
        alive = false;
        const WorldEpochs caught = gate.now();
        session.before_change = [&] { gate.change(WorldChange::Map); };
        change();
        session.before_change = nullptr;
        if (drains == 0 || !alive || gate.now().map == caught.map) {
            std::printf("  %s changed the map past the gate\n", what);
        }
        CHECK(drains >= 1);
        CHECK(alive);
        CHECK(gate.now().map > caught.map);
    };

    drains_first("enter_map", [&] { CHECK(session.enter_map(214, 0)); });
    drains_first("restart_mission", [&] { session.restart_mission(); });
    drains_first("start_at", [&] { session.start_at(214); });
    session.start_mission(*mission);
    const SaveGame save = session.capture();
    drains_first("load", [&] { session.load(save); });
}

void a_back_exit_leaves_the_map() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }

    session.start_mission(*mission);
    session.soldier().god = true;
    const skynet::missions::MissionFile* file = session.mission_file();
    CHECK(file != nullptr);
    if (file == nullptr) {
        return;
    }

    // The mission's own instances: their exits go through the world's links.
    std::string from;
    std::string to;
    for (const retroeng::WorldInstance& instance : file->world().instances()) {
        const int map = skynet::missions::MissionFile::layer_map(instance);
        if (map == 217 && from.empty()) {
            from = instance.id;
        }
        if (map == 213 && to.empty()) {
            to = instance.id;
        }
    }

    CHECK((!from.empty() && !to.empty()));
    CHECK(session.enter_instance(from, 0));
    CHECK(session.enter_instance(to, 0));
    const CampaignControls controls = CampaignControls::create();
    const std::vector<int> exits = session.behaviour()->exits();
    int taken = 0;
    for (const int off : exits) {
        // Each exit is tried from MAP.213 with MAP.217 the map before.
        CHECK(session.enter_instance(from, 0));
        CHECK(session.enter_instance(to, 0));
        // The eye on the gate whose chain takes the doorway.
        const int gate = gate_of(*session.map_file(), off);
        const skynet::formats::MapEntity* at =
            session.map_file()->try_get_entity_at(gate);
        if (at == nullptr) {
            continue;
        }

        const int entered = session.maps_entered();
        session.player().position =
            retroeng::Vec3{static_cast<float>(at->x), -static_cast<float>(at->y),
                           -static_cast<float>(at->z)} -
            retroeng::Vec3{0.0f, skynet::player::PlayerController::eye_height,
                           0.0f};
        for (int i = 0; i < 30 && session.maps_entered() == entered; ++i) {
            retroeng::TickInput input;
            if (i % 2 == 1) {
                input.down = input.pressed = retroeng::TickInput::bit(controls.use);
            }

            controls.tick(session, input);
        }

        if (session.maps_entered() == entered) {
            continue;
        }

        // An exit was taken: it must not land on the map it left.
        CHECK(session.map_number() != 213);
        ++taken;
    }

    CHECK(taken > 0);
}

/// MAP.213's way back takes the soldier to MAP.217, the map he came from: the
/// world's "back" link from MAP.213, walked through the session's tick (the
/// owner's MAP.217 -> MAP.213 -> MAP.213 loop, 6ae639a).
void the_back_link_of_213_returns_to_217() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    if (!mission) {
        return;
    }

    session.start_mission(*mission);
    const skynet::missions::MissionFile* file = session.mission_file();
    CHECK(file != nullptr);
    if (file == nullptr) {
        return;
    }

    // MAP.217's and MAP.213's instances, and the back link out of MAP.213.
    std::string from;
    std::string to;
    for (const retroeng::WorldInstance& instance : file->world().instances()) {
        const int map = skynet::missions::MissionFile::layer_map(instance);
        if (map == 217 && from.empty()) {
            from = instance.id;
        }
        if (map == 213 && to.empty()) {
            to = instance.id;
        }
    }
    const retroeng::WorldLink* back = nullptr;
    for (const retroeng::WorldLink& link : file->world().links()) {
        if (link.from == to && link.back) {
            back = &link;
            break;
        }
    }
    CHECK((!from.empty() && !to.empty()));
    CHECK(back != nullptr);
    if (back == nullptr) {
        return;
    }

    CHECK(session.enter_instance(from, 0));
    CHECK(session.enter_instance(to, 0));
    CHECK(session.map_number() == 213);
    const int gate = gate_of(*session.map_file(), back->source);
    CHECK(gate >= 0);
    char use[32];
    std::snprintf(use, sizeof use, "use 0x%x", gate);
    const PlayScript script =
        PlayScript::parse({use, "until map 217 5", "expect map 217"});
    const std::vector<std::string> script_failures = script.run(session, {});
    for (const std::string& failure : script_failures) {
        std::fprintf(stderr, "  MAP.213 back: %s\n", failure.c_str());
    }
    CHECK(script_failures.empty());
    CHECK(session.map_number() == 217);
    // MAP.217's own instance, not the one left with MAP.217's number.
    CHECK((session.instance() != nullptr && session.instance()->id == from));
}

/// An exit out of a building stands the soldier on the ground: DOS's foot
/// init (v1.01 FUN_0012c02f) puts the feet on the floor under the marker,
/// so he neither drops nor lands (the owner: MAP.283 -> MAP.280 fell 24
/// units and played the landing sound).
void an_exit_outdoors_stands_on_the_ground() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(7);
    if (!mission) {
        return;
    }

    session.start_mission(*mission);
    const skynet::missions::MissionFile* file = session.mission_file();
    CHECK(file != nullptr);
    if (file == nullptr) {
        return;
    }

    // Every way from an interior out to MAP.280, then a second idle.
    const CampaignControls controls = CampaignControls::create();
    const int ramp_set = 46;
    int arrivals = 0;
    for (const retroeng::WorldLink& link : file->world().links()) {
        // Fresh, so the robots met on earlier arrivals do not kill him.
        session.soldier().health = skynet::campaign::Soldier::max_health;
        if (link.back || !link.to || !session.enter_instance(link.from, 0) ||
            session.wld() != nullptr) {
            continue;
        }
        if (!session.enter_instance(*link.to, link.arrival) ||
            session.map_number() != 280) {
            continue;
        }

        ++arrivals;
        const float start = session.player().position.y;
        float landed = 0.0f;
        for (int i = 0; i < 50; ++i) {
            controls.tick(session, retroeng::TickInput{});
            landed = std::max(landed, session.player().landed_speed());
        }

        INFO("arrival marker set " << link.arrival);
        // Set 46 stands on a steep ramp (#90) and slides down it.
        if (link.arrival != ramp_set) {
            CHECK(start - session.player().position.y < 1.0f);
        }
        CHECK(landed <= skynet::audio::PlayerSounds::landing_min_speed);
    }

    CHECK(arrivals > 0);
}

/// MAP.286's exit to marker set 46 of MAP.280 (#90): the marker lies 6 units
/// under a steep ramp (record 0xB820, 1338 there). DOS looks for the floor
/// from 0x4B over the marker (v1.01 FUN_0012c02f) and stands him on the ramp;
/// the port looked from 0x10 under it and dropped him to the terrain inside.
void the_fan_exit_stands_on_ramp() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(8);
    if (!mission) {
        return;
    }
    session.start_mission(*mission);
    REQUIRE(session.mission_file() != nullptr);
    session.soldier().god = true;

    const CampaignControls controls = CampaignControls::create();
    const int ramp_set = 46;
    const float ramp_top = 1338.0f;
    const float trough = 1260.0f;
    int arrivals = 0;
    for (const retroeng::WorldLink& link :
         session.mission_file()->world().links()) {
        if (!link.to || link.arrival != ramp_set ||
            !session.enter_instance(link.from, 0) ||
            !session.enter_instance(*link.to, link.arrival)) {
            continue;
        }

        ++arrivals;
        CHECK(session.map_number() == 280);
        CHECK(session.player().position.y > ramp_top);

        // The ramp is steep: he slides down it, into the trough at 1263, but
        // stays on the structure, over the terrain inside it.
        for (int i = 0; i < 50; ++i) {
            controls.tick(session, retroeng::TickInput{});
        }
        CHECK(session.player().position.y > trough);
    }

    CHECK(arrivals > 0);
}

/// Why the soldier, just arrived, does not stand inside his map: "" when he
/// does. Indoors a roof is over him, outdoors the terrain under him; both
/// have a floor right under his feet.
std::string arrival_fault(GameSession& session) {
    const retroeng::Vec3 feet = session.player().position;
    const retroeng::Vec3 chest{0.0f, 60.0f, 0.0f};
    const float reach = 4096.0f;
    const float stand = 4.0f;

    const skynet::formats::WldTerrain* wld = session.wld();
    const float ground =
        wld != nullptr ? static_cast<float>(wld->height_at(feet.x, -feet.z))
                       : -std::numeric_limits<float>::max();
    if (feet.y < ground - 1.0f) {
        return "under the terrain";
    }

    retroeng::physics::Hit hit;
    const bool floor =
        feet.y - ground < stand ||
        session.world().ground_probe(session.player().body(), feet, stand,
                                     hit);
    if (!floor) {
        return "no floor under the feet";
    }
    if (wld == nullptr &&
        !session.world().raycast(feet + chest, retroeng::Vec3::unit_y(),
                                 reach, hit)) {
        return "nothing over him indoors (on the roof)";
    }
    return "";
}

/// True when the soldier arrives on foot: a vehicle keeps the marker's
/// height (its own DOS init), so only the foot arrivals stand on a floor.
bool on_foot(const GameSession& session, const GameData& data,
             const skynet::missions::Mission& mission) {
    return VehicleModes::for_mission(data.game(), &mission,
                                     session.map_number()) == VehicleMode::Foot;
}

/// MAP.286's own start (`map 286`, and MAP.281's door to it, set 0): the
/// marker's feet are 88 units under a ceiling and 40 over the floor. DOS
/// looks for the floor from 0x4B over the marker but takes only faces
/// that look up (v1.01 FUN_00138ebf), so he stands on the floor; the port
/// took the ceiling's back and stood him on the roof.
void the_start_of_286_is_inside() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    session.start_at(286);
    REQUIRE(session.map_number() == 286);
    const float marker_feet = -86.0f;
    CHECK(arrival_fault(session) == "");
    CHECK(session.player().position.y < marker_feet);
}

/// Every map's own start and every exit of every mission stand the soldier
/// inside the map he arrives in (MAP.286's start stood him on the roof).
void every_arrival_is_inside() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    int arrivals = 0;
    for (const skynet::missions::Mission& mission :
         session.table().missions()) {
        session.start_mission(mission);
        const skynet::missions::MissionFile* file = session.mission_file();
        if (file == nullptr) {
            continue;
        }

        // Each map's own start, MAP.251's too: it has no start marker, yet
        // `map 251` must not stand him on the roof.
        for (const retroeng::WorldInstance& instance :
             file->world().instances()) {
            if (!session.enter_instance(instance.id, 0) ||
                !on_foot(session, *data, mission)) {
                continue;
            }
            ++arrivals;
            INFO("mission " << mission.number << " MAP." << session.map_number()
                            << " start " << session.player().position.x << " "
                            << session.player().position.y << " "
                            << session.player().position.z);
            CHECK(arrival_fault(session) == "");
        }

        // Each exit, entered from its own map.
        for (const retroeng::WorldLink& link : file->world().links()) {
            if (link.back || !link.to || !session.enter_instance(link.from, 0)) {
                continue;
            }
            const int from = session.map_number();
            if (!session.enter_instance(*link.to, link.arrival)) {
                continue;
            }
            if (!on_foot(session, *data, mission)) {
                continue;
            }
            ++arrivals;
            INFO("mission " << mission.number << " MAP." << from << " exit "
                            << link.source << " -> MAP."
                            << session.map_number() << " set " << link.arrival
                            << " at " << session.player().position.x << " "
                            << session.player().position.y << " "
                            << session.player().position.z);
            CHECK(arrival_fault(session) == "");
        }
    }

    CHECK(arrivals > 0);
}

/// The campaign's default keys bind on every platform's key names (#74,
/// C# CampaignControlsTests).
void controls_bind_every_platforms_key_names() {
    using retroeng::platform::ActionSet;
    using retroeng::platform::Input;
    using skynet::campaign::CampaignControls;

    const CampaignControls c = CampaignControls::create();
    Input defaults(&c.actions);
    CHECK(defaults.bindings(c.slide) == std::vector<std::string>{"Left Alt"});

    // macOS's SDL names Alt "Left Option": a binding saved there must load
    // anywhere.
    ActionSet actions;
    const int slide = actions.add("Slide", {"Left Option"});
    Input mac(&actions);
    CHECK(mac.bindings(slide).size() == 1);
}

TEST_SUITE("campaign") {

TEST_CASE("campaign: controls bind every platforms key names") {
    controls_bind_every_platforms_key_names();
}

TEST_CASE("campaign: the dos items") {
    the_dos_items();
}

TEST_CASE("campaign: the dos table") {
    the_dos_table();
}

TEST_CASE("campaign: no mods is the dos table") {
    no_mods_is_the_dos_table();
}

TEST_CASE("campaign: a mod changes an item by sprite") {
    a_mod_changes_an_item_by_sprite();
}

TEST_CASE("campaign: a row that is not an item throws") {
    a_row_that_is_not_an_item_throws();
}

TEST_CASE("campaign: controls bind the campaign actions") {
    controls_bind_the_campaign_actions();
}

TEST_CASE("campaign: controls read the weapon keys") {
    controls_read_the_weapon_keys();
}

TEST_CASE("campaign: play script parses steps") {
    play_script_parses_steps();
}

TEST_CASE("campaign: real session tests") {
    real_session_tests();
}

TEST_CASE("campaign: a vehicle rig boards and saves") {
    a_vehicle_rig_boards_and_saves();
}

TEST_CASE("campaign: a play script runs") {
    a_play_script_runs();
}

TEST_CASE("campaign: a map change warns before the robots go") {
    a_map_change_warns_before_the_robots_go();
}

TEST_CASE("campaign: every robot drop warns first") {
    every_robot_drop_warns_first();
}

TEST_CASE("campaign: every change drains then moves the map epoch") {
    every_change_drains_then_moves_the_map_epoch();
}

TEST_CASE("campaign: a back exit leaves the map") {
    a_back_exit_leaves_the_map();
}

TEST_CASE("campaign: the back link of 213 returns to 217") {
    the_back_link_of_213_returns_to_217();
}

TEST_CASE("campaign: an exit outdoors stands on the ground") {
    an_exit_outdoors_stands_on_the_ground();
}

TEST_CASE("campaign: the fan exit stands on the ramp") {
    the_fan_exit_stands_on_ramp();
}

TEST_CASE("campaign: the start of 286 is inside") {
    the_start_of_286_is_inside();
}

TEST_CASE("campaign: every arrival is inside") {
    every_arrival_is_inside();
}

}  // TEST_SUITE

}  // namespace skynet_tests
