// Play > Preview's Inspect overlay: a robot's, a destructible's and a
// trigger's label lines, which get one, the inspect command and its prefs,
// the labels' projection and the chain lines' cut at the camera. The record
// index test needs the game's data (SKYNET_TEST_DATA); skipped without it.

#include "support/test_support.h"

#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/math.h"
#include "editor/editor_prefs.h"
#include "editor/inspect_labels.h"
#include "editor/inspect_model.h"
#include "editor/inspect_window.h"
#include "editor/level_entry.h"
#include "editor/trigger_driver.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "gameplay/campaign/destruction_table.h"
#include "gameplay/campaign/pickup_table.h"
#include "world/behaviour/behaviour_model.h"
#include "world/behaviour/mission_progress.h"

namespace skynet_tests {
namespace {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using skynet::campaign::DestructionTable;
using skynet::campaign::PickupItem;
using skynet::editor::DestructibleFacts;
using skynet::editor::EditorPrefs;
using skynet::editor::InspectLabels;
using skynet::editor::InspectModel;
using skynet::editor::InspectPart;
using skynet::editor::InspectWindow;
using skynet::editor::LabelDetail;
using skynet::editor::LevelEntry;
using skynet::editor::RecordIndex;
using skynet::editor::RecordLife;
using skynet::editor::RobotFacts;
using skynet::editor::RobotLife;
using skynet::editor::Toggle;
using skynet::editor::TriggerFacts;

RobotFacts walker() {
    RobotFacts f;
    f.name = "t800";
    f.type = 12;
    f.state = 7;
    f.hp = 120.4f;
    f.max_hp = 300.0f;
    f.damage = {25};
    f.alert = "Combat";
    f.sees = true;
    f.scripted = true;
    f.pc = 0x12a5f0;
    f.anim = 0x12b010;
    f.wait = 0.4f;
    f.distance = 1234.4f;
    return f;
}

DestructibleFacts crate() {
    DestructibleFacts f;
    f.name = "CRATE  @73120  0x18 destructible (stage)";
    f.pooled = true;
    f.hp = 40.2f;
    f.max_hp = 100.0f;
    f.stage = 1;
    f.stages = 3;
    f.drops = {"MEDKIT", "nothing"};
    f.blast = 200;
    f.sets_off = "DOOR  @74000  0x3F slide X +64";
    f.distance = 1234.4f;
    return f;
}

TriggerFacts gate() {
    TriggerFacts f;
    f.name = "GATE  @74213  0xEF use gate";
    f.mode = "use";
    f.starts = 3;
    f.first = "DOOR  @74000  0x3F slide X +64";
    f.distance = 99.6f;
    return f;
}

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (skipped otherwise).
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

}  // namespace

TEST_SUITE("inspect") {

TEST_CASE("inspect: a robot's label says what it is and runs") {
    const std::vector<std::string> lines = InspectLabels::robot_lines(walker());
    REQUIRE(lines.size() == 5);
    CHECK(lines[0] == "t800 #12 walker");
    CHECK(lines[1] == "hp 120/300  dmg 25");
    CHECK(lines[2] == "active  ai Combat, sees");
    CHECK(lines[3] == "AIS pc 12A5F0 anim 12B010 wait 0.40");
    CHECK(lines[4] == "1234 u");
}

TEST_CASE("inspect: no gun, no script, waiting") {
    RobotFacts f = walker();
    f.damage.clear();
    f.scripted = false;
    f.life = RobotLife::Waiting;
    f.sees = false;
    f.alert = "calm";
    const std::vector<std::string> lines = InspectLabels::robot_lines(f);
    CHECK(lines[1] == "hp 120/300  dmg -");
    CHECK(lines[2] == "waiting  ai calm");
    CHECK(lines[3] == "AIS none");

    f.damage = {25, 60};
    CHECK(InspectLabels::robot_lines(f)[1] == "hp 120/300  dmg 25+60");
}

TEST_CASE("inspect: labels by toggle, life and distance") {
    EditorPrefs prefs;
    InspectModel model(prefs, {});
    RobotFacts f = walker();
    CHECK(model.keeps(f));

    model.set(InspectPart::Robots, Toggle::Off);
    CHECK_FALSE(model.keeps(f));
    model.set(InspectPart::Robots, Toggle::On);

    // The dead ones only when asked for.
    f.life = RobotLife::Dead;
    CHECK_FALSE(model.keeps(f));
    model.set(InspectPart::Dead, Toggle::On);
    CHECK(model.keeps(f));

    f.distance = prefs.inspect_distance + 1.0f;
    CHECK_FALSE(model.keeps(f));
}

TEST_CASE("inspect: the command sets the prefs and marks them") {
    EditorPrefs prefs;
    int changes = 0;
    InspectModel model(prefs, [&changes] { ++changes; });
    retroeng::commands::CommandRegistry registry;
    model.register_commands(registry);

    CHECK(registry.run("inspect").front() ==
          "inspect: info on, robots on, dead off, destructibles off, "
          "triggers off, distance 4000, window off");

    registry.run("inspect robots off");
    registry.run("inspect info");
    CHECK_FALSE(prefs.inspect_robots);
    CHECK_FALSE(prefs.inspect_info);
    CHECK(changes == 2);

    // Unchanged: no write.
    registry.run("inspect robots off");
    CHECK(changes == 2);

    registry.run("inspect distance 2500");
    CHECK(prefs.inspect_distance == doctest::Approx(2500.0f));
    registry.run("inspect distance 5");
    CHECK(prefs.inspect_distance == doctest::Approx(2500.0f));

    registry.run("inspect nonsense on");
    CHECK(changes == 3);
}

TEST_CASE("inspect: the game pauses while the window has the cursor") {
    EditorPrefs prefs;
    InspectModel model(prefs, {});
    CHECK_FALSE(model.pauses());

    model.set(InspectPart::Window, Toggle::On);
    model.set_interactive(Toggle::On);
    CHECK(model.pauses());

    // F8 again, a shut window or a new preview plays on.
    model.set_interactive(Toggle::Off);
    CHECK_FALSE(model.pauses());
    model.set_interactive(Toggle::On);
    model.set(InspectPart::Window, Toggle::Off);
    CHECK_FALSE(model.pauses());
    model.set_interactive(Toggle::On);
    model.start();
    CHECK_FALSE(model.pauses());
}

TEST_CASE("inspect: a map entered again is another entry") {
    // Nothing read yet matches no real entry.
    CHECK(LevelEntry{} != LevelEntry{210, 0});

    // The same map after an exit back or a restart: read again.
    const LevelEntry first{210, 1};
    CHECK(first == LevelEntry{210, 1});
    CHECK(first != LevelEntry{210, 2});
    CHECK(first != LevelEntry{211, 1});
}

TEST_CASE("inspect: a shut window gives the mouse back") {
    EditorPrefs prefs;
    InspectModel model(prefs, {});
    model.set(InspectPart::Window, Toggle::On);
    model.set_interactive(Toggle::On);
    model.set(InspectPart::Window, Toggle::Off);
    CHECK_FALSE(model.interactive());
}

TEST_CASE("inspect: labels project in front, none behind") {
    // The camera at the origin looking down -Z.
    const Mat4 projection = Mat4::create_perspective_field_of_view(
        1.2f, 2.0f, 1.0f, 10000.0f);
    const Vec2 origin{10.0f, 20.0f};
    const Vec2 size{800.0f, 400.0f};

    const std::optional<Vec2> ahead = InspectWindow::project(
        Vec3{0.0f, 0.0f, -100.0f}, projection, origin, size);
    REQUIRE(ahead);
    CHECK(ahead->x == doctest::Approx(410.0f));
    CHECK(ahead->y == doctest::Approx(220.0f));

    // Up is up the screen.
    const std::optional<Vec2> above = InspectWindow::project(
        Vec3{0.0f, 10.0f, -100.0f}, projection, origin, size);
    REQUIRE(above);
    CHECK(above->y < ahead->y);

    CHECK_FALSE(InspectWindow::project(Vec3{0.0f, 0.0f, 100.0f}, projection,
                                       origin, size));
}

TEST_CASE("inspect: a destructible's label says its pool, drops, chain") {
    const std::vector<std::string> lines =
        InspectLabels::destructible_lines(crate());
    REQUIRE(lines.size() == 6);
    CHECK(lines[0] == "CRATE  @73120  0x18 destructible (stage)");
    CHECK(lines[1] == "hp 40/100  stage 2/3");
    CHECK(lines[2] == "intact");
    CHECK(lines[3] == "drops MEDKIT|nothing  blast 200");
    CHECK(lines[4] == "sets off DOOR  @74000  0x3F slide X +64");
    CHECK(lines[5] == "1234 u");
}

TEST_CASE("inspect: a spent wreck with no pool, drops or chain") {
    DestructibleFacts f = crate();
    f.pooled = false;
    f.drops.clear();
    f.blast = 0;
    f.sets_off.clear();
    f.life = RecordLife::Spent;
    const std::vector<std::string> lines = InspectLabels::destructible_lines(f);
    REQUIRE(lines.size() == 4);
    CHECK(lines[1] == "hp -  stage 2/3");
    CHECK(lines[2] == "destroyed");
    CHECK(lines[3] == "1234 u");

    f.stages = 0;
    f.blast = 50;
    const std::vector<std::string> blast = InspectLabels::destructible_lines(f);
    CHECK(blast[1] == "hp -");
    CHECK(blast[3] == "blast 50");
}

TEST_CASE("inspect: a trigger's label says its mode, state and chain") {
    TriggerFacts f = gate();
    std::vector<std::string> lines = InspectLabels::trigger_lines(f);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "GATE  @74213  0xEF use gate");
    CHECK(lines[1] == "use  armed");
    CHECK(lines[2] == "starts 3: DOOR  @74000  0x3F slide X +64");
    CHECK(lines[3] == "100 u");

    f.life = RecordLife::Spent;
    f.mode = "exit";
    f.starts = 0;
    lines = InspectLabels::trigger_lines(f);
    CHECK(lines[1] == "exit  spent");
    CHECK(lines[2] == "starts nothing");
}

TEST_CASE("inspect: far labels are one line, near ones full") {
    CHECK(InspectLabels::detail_at(InspectLabels::full_distance) ==
          LabelDetail::Full);
    CHECK(InspectLabels::detail_at(InspectLabels::full_distance + 1.0f) ==
          LabelDetail::Short);

    // A robot's: name and hp, no AIS line.
    CHECK(InspectLabels::robot_lines(walker(), LabelDetail::Short) ==
          std::vector<std::string>{"t800  hp 120/300"});

    // A destructible's: its pool, or whether it stands.
    DestructibleFacts crate_facts = crate();
    CHECK(InspectLabels::destructible_lines(crate_facts, LabelDetail::Short) ==
          std::vector<std::string>{
              "CRATE  @73120  0x18 destructible (stage)  hp 40/100"});
    crate_facts.pooled = false;
    crate_facts.life = RecordLife::Spent;
    CHECK(InspectLabels::destructible_lines(crate_facts, LabelDetail::Short) ==
          std::vector<std::string>{
              "CRATE  @73120  0x18 destructible (stage)  destroyed"});

    // A trigger's: armed or spent.
    TriggerFacts gate_facts = gate();
    CHECK(InspectLabels::trigger_lines(gate_facts, LabelDetail::Short) ==
          std::vector<std::string>{"GATE  @74213  0xEF use gate  armed"});
    gate_facts.life = RecordLife::Spent;
    CHECK(InspectLabels::trigger_lines(gate_facts, LabelDetail::Short) ==
          std::vector<std::string>{"GATE  @74213  0xEF use gate  spent"});
}

TEST_CASE("inspect: drops name items, scenery and nothing, each once") {
    // Type 1 -> list 0; type 2 has no list; list 0: medkit, a wreck sprite,
    // nothing, the medkit again.
    const int medkit = (214 << 7) | 2;
    const int wreck = (201 << 7) | 5;
    const DestructionTable table({-1, 0, -1}, {{medkit, wreck, 0, medkit}});
    std::map<int, PickupItem> items;
    items[medkit].message_key = "Str_MEDKIT";

    CHECK(InspectLabels::drop_names(1, table, items) ==
          std::vector<std::string>{"MEDKIT", "sprite 201/5", "nothing"});
    CHECK(InspectLabels::drop_names(2, table, items).empty());
    CHECK(InspectLabels::drop_names(99, table, items).empty());
}

TEST_CASE("inspect: record labels by toggle and distance; their command") {
    EditorPrefs prefs;
    int changes = 0;
    InspectModel model(prefs, [&changes] { ++changes; });
    retroeng::commands::CommandRegistry registry;
    model.register_commands(registry);
    CHECK_FALSE(model.keeps(InspectPart::Destructibles, 10.0f));
    CHECK_FALSE(model.keeps(InspectPart::Triggers, 10.0f));

    registry.run("inspect destructibles on");
    registry.run("inspect triggers");
    CHECK(prefs.inspect_destructibles);
    CHECK(prefs.inspect_triggers);
    CHECK(changes == 2);
    CHECK(model.keeps(InspectPart::Destructibles, 10.0f));
    CHECK(model.keeps(InspectPart::Triggers, 10.0f));
    CHECK_FALSE(
        model.keeps(InspectPart::Triggers, prefs.inspect_distance + 1.0f));

    registry.run("inspect triggers off");
    CHECK_FALSE(prefs.inspect_triggers);
    CHECK(registry.run("inspect").front() ==
          "inspect: info on, robots on, dead off, destructibles on, "
          "triggers off, distance 4000, window off");
}

TEST_CASE("inspect: a first preview shows the lines and robots only") {
    const EditorPrefs prefs;
    CHECK(prefs.inspect_info);
    CHECK(prefs.inspect_robots);
    CHECK_FALSE(prefs.inspect_dead);
    CHECK_FALSE(prefs.inspect_destructibles);
    CHECK_FALSE(prefs.inspect_triggers);
}

TEST_CASE("inspect: the prefs keep the record toggles") {
    EditorPrefs prefs;
    CHECK(prefs.get("inspectDestructibles") ==
          std::optional<std::string>("false"));
    CHECK(prefs.get("inspectTriggers") == std::optional<std::string>("false"));

    // Set by the file's names, read back as the file would be.
    std::optional<std::string> error;
    std::optional<EditorPrefs> back =
        prefs.with("inspectDestructibles", "true", error);
    REQUIRE(back);
    back = back->with("inspectTriggers", "true", error);
    REQUIRE(back);
    CHECK(back->inspect_destructibles);
    CHECK(back->inspect_triggers);
}

TEST_CASE("inspect: a chain line is cut where it passes behind the camera") {
    const Mat4 projection = Mat4::create_perspective_field_of_view(
        1.2f, 2.0f, 1.0f, 10000.0f);
    const Vec2 origin{0.0f, 0.0f};
    const Vec2 size{800.0f, 400.0f};

    const auto ahead =
        InspectWindow::segment(Vec3{0.0f, 0.0f, -100.0f},
                               Vec3{10.0f, 0.0f, -100.0f}, projection, origin,
                               size);
    REQUIRE(ahead);
    CHECK(ahead->first.x == doctest::Approx(400.0f));
    CHECK(ahead->second.x > ahead->first.x);

    // One end behind: still drawn, the near end kept where it was.
    const auto across =
        InspectWindow::segment(Vec3{0.0f, 0.0f, -100.0f},
                               Vec3{0.0f, -10.0f, 100.0f}, projection, origin,
                               size);
    REQUIRE(across);
    CHECK(across->first.y == doctest::Approx(200.0f));
    CHECK(across->second.y > across->first.y);

    CHECK_FALSE(InspectWindow::segment(Vec3{0.0f, 0.0f, 100.0f},
                                       Vec3{5.0f, 0.0f, 200.0f}, projection,
                                       origin, size));
}

TEST_CASE("inspect: a chain line's arrowhead points at the record") {
    // A line to the right: the tip at its end, the back left of it, the
    // two corners either side.
    const auto head =
        InspectWindow::arrowhead(Vec2{0.0f, 50.0f}, Vec2{100.0f, 50.0f});
    REQUIRE(head);
    CHECK((*head)[0].x == doctest::Approx(100.0f));
    CHECK((*head)[0].y == doctest::Approx(50.0f));
    CHECK((*head)[1].x < 100.0f);
    CHECK((*head)[1].x == doctest::Approx((*head)[2].x));
    CHECK((*head)[1].y + (*head)[2].y == doctest::Approx(100.0f));
    CHECK((*head)[1].y != doctest::Approx((*head)[2].y));

    // Shorter than the head: none.
    CHECK_FALSE(InspectWindow::arrowhead(Vec2{0.0f, 0.0f}, Vec2{2.0f, 0.0f}));
}

TEST_CASE("inspect: the distance slider stops at 20000") {
    EditorPrefs prefs;
    InspectModel model(prefs, {});
    model.set_distance(50000.0f);
    CHECK(model.distance() == doctest::Approx(20000.0f));
}

TEST_CASE("inspect: the real maps' records and their live state") {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    REQUIRE(data != nullptr);
    const skynet::formats::TransfrmPrs prs =
        skynet::behaviour::BehaviourModel::load_transfrm(*data);
    const std::map<int, PickupItem> no_items;

    int broken = 0;
    int walked = 0;
    for (const int number : {210, 230, 232}) {
        const std::optional<skynet::formats::MapFile> map =
            data->load_map(number);
        REQUIRE(map.has_value());
        skynet::behaviour::MissionProgress mission(5);
        skynet::editor::Driver driver =
            skynet::editor::Driver::ready(*map, prs, mission);
        skynet::behaviour::LevelBehaviour& level = driver.behaviour();
        const RecordIndex index = InspectLabels::index(
            *map, level, DestructionTable::empty(), no_items);
        INFO("MAP." << number);
        CHECK_FALSE(index.destructibles.empty());
        CHECK_FALSE(index.triggers.empty());

        // A pool broken: its label greys and says so.
        for (const RecordIndex::Destructible& entry : index.destructibles) {
            if (!entry.pooled || level.spent(entry.key)) {
                continue;
            }
            CHECK(InspectLabels::facts(entry, level, Vec3{}).life ==
                  RecordLife::Live);
            level.hit(entry.key, entry.max_hp + 1.0f);
            const DestructibleFacts after =
                InspectLabels::facts(entry, level, Vec3{});
            CHECK(after.life == RecordLife::Spent);
            CHECK(InspectLabels::destructible_lines(after)[2] == "destroyed");
            ++broken;
            break;
        }

        // A pad walked on is spent; every trigger's chain has its points.
        for (const RecordIndex::Trigger& entry : index.triggers) {
            CHECK((entry.path.empty() == entry.first.empty()));
            if (entry.mode != "walk") {
                continue;
            }
            CHECK(InspectLabels::facts(entry, level, Vec3{}).life ==
                  RecordLife::Live);
            level.walk_on(entry.key);
            CHECK(InspectLabels::facts(entry, level, Vec3{}).life ==
                  RecordLife::Spent);
            ++walked;
        }
    }
    CHECK(broken > 0);
    CHECK(walked > 0);
}

}  // TEST_SUITE

}  // namespace skynet_tests
