#include "support/test_support.h"

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/overlay_text.h"
#include "retroeng/render/view.h"

#include "ui/devtools/game_lines.h"
#include "ui/devtools/objective_pointer.h"
#include "core/game_zones.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet_tests {
namespace {

using retroeng::devtools::OverlaySample;
using retroeng::devtools::OverlayTarget;
using retroeng::devtools::OverlayText;
using retroeng::devtools::SystemSample;
using skynet::devtools::GameLines;
using skynet::devtools::GameZones;
using skynet::devtools::ObjectiveReport;
using skynet::devtools::PlayerSample;
using skynet::devtools::RobotSample;

void game_zones_tests() {
    const std::vector<retroeng::ZoneId>& zones = GameZones::all();
    CHECK_EQ(std::size_t{21}, zones.size());
    CHECK_EQ(std::string("Session"), GameZones::session.name());
    CHECK_EQ(std::string("Save capture"), GameZones::capture.name());
    CHECK_EQ(std::string("Music synth"), GameZones::music_synth.name());

    // Every zone is registered once: the ids differ.
    for (std::size_t i = 0; i < zones.size(); ++i) {
        for (std::size_t j = i + 1; j < zones.size(); ++j) {
            CHECK(zones[i] != zones[j]);
        }
    }
}

void game_lines_tests() {
    PlayerSample player;
    player.map = 210;
    player.mission = 1;
    player.phase = "Playing";
    player.feet = retroeng::Vec3{1200.0f, 64.0f, -3400.0f};
    player.yaw_degrees = 90.0f;
    player.view = "on foot";
    player.vehicle = "on foot";
    player.health = 1000.0f;
    player.armour = 0.5f;
    const std::vector<std::string> player_lines = GameLines::player(player);
    CHECK_EQ(std::size_t{2}, player_lines.size());
    if (player_lines.size() == 2) {
        CHECK_EQ(std::string("MAP.210 mission 1 Playing; feet 1200 64 -3400; "
                             "yaw 90 pitch 0; on foot"),
                 player_lines[0]);
        CHECK_EQ(std::string("on foot; health 1000, armour 50 %"),
                 player_lines[1]);
    }
    player.map = 7;
    player.mission = 0;
    player.noclip = true;
    const std::vector<std::string> no_mission = GameLines::player(player);
    CHECK_EQ(std::string("MAP.007 mission - Playing; feet 1200 64 -3400; "
                         "yaw 90 pitch 0; on foot"),
             no_mission[0]);
    CHECK_EQ(std::string("on foot; health 1000, armour 50 %; noclip"),
             no_mission[1]);

    RobotSample robots;
    robots.alive = 12;
    robots.dead = 3;
    robots.waiting = 2;
    robots.path_moving = 1;
    robots.path_finished = 0;
    robots.path_total = 3;
    CHECK_EQ(std::string("robots 12 alive, 3 dead, 2 waiting; path vehicles "
                         "1 moving, 0 finished of 3"),
             GameLines::robots(robots));

    // The frame's draws by pass group: what the scene costs apart from
    // shadows and the HUD.
    retroeng::render::RenderStats stats;
    stats.scene = {120, 7000};
    stats.shadows = {300, 21000};
    stats.canvas = {40, 1800};
    stats.post = {6, 12};
    CHECK_EQ(std::string("draws/triangles: scene 120/7000, shadows "
                         "300/21000, HUD 40/1800, post 6/12"),
             GameLines::passes(stats));

    CHECK_EQ(std::size_t{1}, GameLines::objectives(ObjectiveReport::none()).size());
    CHECK_EQ(std::string("no mission"),
             GameLines::objectives(ObjectiveReport::none())[0]);

    ObjectiveReport report;
    report.mission = 1;
    report.total = 5;
    report.left = 3;
    report.pending = {"[M2] Destroy the radar dish."};
    OverlayTarget target;
    target.position = retroeng::Vec3{0.0f, 0.0f, 0.0f};
    target.text = "act 27";
    target.distance = 1234.0f;
    report.target = target;
    const std::vector<std::string> objective_lines =
        GameLines::objectives(report);
    CHECK_EQ(std::size_t{3}, objective_lines.size());
    if (objective_lines.size() == 3) {
        CHECK_EQ(std::string("mission 1: objectives 5, done 2, left 3"),
                 objective_lines[0]);
        CHECK_EQ(std::string("  [M2] Destroy the radar dish."),
                 objective_lines[1]);
        CHECK_EQ(std::string("> act 27  1234 u"), objective_lines[2]);
    }

    // The overlay's lines: the engine's, then every part of the game's.
    OverlaySample sample;
    sample.system = SystemSample{};
    sample.extra = GameLines::lines(PlayerSample{}, RobotSample{}, report);
    const std::vector<std::string> lines = OverlayText::lines(sample);
    const std::vector<std::string> starts{
        "FPS ", "GC heap ", "draw calls ", "GPU ", "MAP.", "; health ",
        "robots ", "mission 1", "  [M2] ", "> act 27"};
    CHECK_EQ(starts.size(), lines.size());
    if (starts.size() == lines.size()) {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            CHECK_EQ(starts[i], lines[i].substr(0, starts[i].size()));
        }
    }
}

/// Future Shock's data with SkyNET's, when SKYNET_TEST_DATA names
/// SkyNET's folder and Future Shock's is installed beside it.
std::unique_ptr<skynet::formats::GameData> shock_data() {
    const char* value = std::getenv("SKYNET_TEST_DATA");
    if (value == nullptr || *value == '\0') {
        return nullptr;
    }
    const std::optional<std::string> fs =
        skynet::formats::GameDataLocator::other_game_dir(value);
    if (!fs) {
        return nullptr;
    }
    return skynet::formats::GameData::open(*fs, value);
}

/// Future Shock mission 10 (tests/saves/stuck-map100.sav): the briefing's
/// one entry is [M1], but MAP.100's only objective record is act 0x27
/// ([M2]), raised by the CHURCH's proximity act. Any objective act takes
/// one off DOS's counter, so the pointer leads there.
void points_at_any_objective_act() {
    const std::unique_ptr<skynet::formats::GameData> data = shock_data();
    if (!data) {
        return;
    }

    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/stuck-map100.sav");
    REQUIRE(!bytes.empty());
    skynet::campaign::GameSession session(*data);
    skynet::vehicles::VehicleRig rig(session);
    session.load(skynet::campaign::SaveFile::read(bytes));

    skynet::devtools::ObjectivePointer pointer;
    const ObjectiveReport report = pointer.find(session);
    CHECK_EQ(1, report.left);
    REQUIRE(report.target.has_value());
    CHECK(report.target->text.find("act 27") != std::string::npos);
    CHECK(report.target->text.find("CHURCH") != std::string::npos);
}

/// The church is reachable: arriving there ends mission 10.
void church_ends_mission_10() {
    const std::unique_ptr<skynet::formats::GameData> data = shock_data();
    if (!data) {
        return;
    }

    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/stuck-map100.sav");
    REQUIRE(!bytes.empty());
    skynet::campaign::GameSession session(*data);
    skynet::vehicles::VehicleRig rig(session);
    session.load(skynet::campaign::SaveFile::read(bytes));
    session.soldier().god = true;

    const skynet::formats::MapFile& map = *session.map_file();
    const skynet::formats::MapEntity* church = nullptr;
    for (const skynet::formats::MapEntity& e : map.entities()) {
        if (e.name_index >= 0 &&
            e.name_index < static_cast<int>(map.names().size()) &&
            map.names()[static_cast<std::size_t>(e.name_index)] == "CHURCH") {
            church = &e;
        }
    }
    REQUIRE(church != nullptr);

    session.player().position =
        skynet::behaviour::BehaviourModel::position(*church);
    for (int t = 0; t < 120 && !session.progress().complete(); ++t) {
        session.tick(retroeng::TickInput{}, skynet::player::PlayerActions{},
                     skynet::weapons::WeaponInput{}, false);
    }
    CHECK(session.progress().complete());
}

}  // namespace

TEST_SUITE("devtools") {

TEST_CASE("devtools: game zones tests") {
    game_zones_tests();
}

TEST_CASE("devtools: game lines tests") {
    game_lines_tests();
}

TEST_CASE("devtools: points at any objective act") {
    points_at_any_objective_act();
}

TEST_CASE("devtools: church ends mission 10") {
    church_ends_mission_10();
}

}  // TEST_SUITE

}  // namespace skynet_tests
