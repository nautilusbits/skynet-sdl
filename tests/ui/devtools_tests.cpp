#include "support/test_support.h"

#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/overlay_text.h"

#include "ui/devtools/game_lines.h"
#include "core/game_zones.h"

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

}  // namespace

TEST_SUITE("devtools") {

TEST_CASE("devtools: game zones tests") {
    game_zones_tests();
}

TEST_CASE("devtools: game lines tests") {
    game_lines_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
