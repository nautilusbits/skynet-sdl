#include "support/test_support.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/demo_file.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/loop.h"
#include "formats/game_data.h"
#include "gameplay/campaign/game_session.h"
#include "assets/missions/mission_table.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/demos/campaign_demo.h"
#include "gameplay/demos/demo_runner.h"
#include "gameplay/demos/session_hash.h"
#include "gameplay/enemies/difficulty.h"
#include "assets/mods/mod_content.h"

namespace skynet_tests {

using skynet::formats::GameData;
using skynet::campaign::CampaignControls;
using skynet::campaign::GameSession;
using skynet::campaign::SaveFile;
using skynet::campaign::SaveGame;
using skynet::demos::CampaignDemo;
using skynet::demos::CampaignPlayback;
using skynet::demos::CampaignRecorder;
using skynet::demos::DemoRun;
using skynet::demos::DemoStartKind;
using skynet::demos::HeadlessCampaign;
using skynet::demos::SessionHash;
using skynet::enemies::Difficulty;
using skynet::enemies::DifficultyLevel;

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
        std::snprintf(suffix, sizeof(suffix), "skynet-demos-tests-%d-%d",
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

bool ends_with(const std::string& text, const std::string& tail) {
    return text.size() >= tail.size() &&
           text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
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

void session_hash_names() {
    const std::vector<std::string> components(
        SessionHash::components().begin(), SessionHash::components().end());
    CHECK_EQ(std::size_t{6}, components.size());
    if (components.size() == 6) {
        CHECK_EQ(std::string("player"), components[0]);
        CHECK_EQ(std::string("weapons"), components[1]);
        CHECK_EQ(std::string("robots"), components[2]);
        CHECK_EQ(std::string("level"), components[3]);
        CHECK_EQ(std::string("random"), components[4]);
        CHECK_EQ(std::string("session"), components[5]);
    }

    const std::vector<std::string> probes(SessionHash::probe_names().begin(),
                                          SessionHash::probe_names().end());
    CHECK_EQ(std::size_t{6}, probes.size());
    if (probes.size() == 6) {
        CHECK_EQ(std::string("x"), probes[0]);
        CHECK_EQ(std::string("y"), probes[1]);
        CHECK_EQ(std::string("z"), probes[2]);
        CHECK_EQ(std::string("yaw"), probes[3]);
        CHECK_EQ(std::string("health"), probes[4]);
        CHECK_EQ(std::string("armour"), probes[5]);
    }
}

void demo_paths() {
    CHECK(ends_with(CampaignDemo::path_of("run"),
                    retroeng::path_join("demos", "run.sndemo")));
    CHECK(ends_with(CampaignDemo::path_of("run.sndemo"),
                    retroeng::path_join("demos", "run.sndemo")));
    CHECK(ends_with(CampaignDemo::path_of("run.SNDEMO"),
                    retroeng::path_join("demos", "run.SNDEMO")));
    CHECK_EQ(std::string("folder/name.sndemo"),
             CampaignDemo::path_of("folder/name"));
    CHECK_EQ(std::string("folder/name.txt"),
             CampaignDemo::path_of("folder/name.txt"));
    CHECK_EQ(std::string("C:\\demos\\run.sndemo"),
             CampaignDemo::path_of("C:\\demos\\run"));
    CHECK_EQ(retroeng::path_join("elsewhere", "run.sndemo"),
             CampaignDemo::path_of("run", std::string("elsewhere")));
}

void demo_lines() {
    CHECK_EQ(std::string("god on"), CampaignDemo::line({"god", "on"}));
    CHECK_EQ(std::string("say \"hello world\""),
             CampaignDemo::line({"say", "hello world"}));
    CHECK_EQ(std::string("\"\""), CampaignDemo::line({""}));
    CHECK_EQ(std::string("\"a;b\""), CampaignDemo::line({"a;b"}));
    CHECK_EQ(std::string("\"qq\""), CampaignDemo::line({"q\"q"}));
    CHECK_EQ(std::string(""), CampaignDemo::line({}));
}

void demo_start_kind_and_difficulty() {
    retroeng::DemoData demo;
    CHECK_THROWS(CampaignDemo::start_kind(demo));

    demo.set_field(CampaignDemo::key_start, "mission");
    CHECK(CampaignDemo::start_kind(demo) == DemoStartKind::Mission);
    demo.set_field(CampaignDemo::key_start, "save");
    CHECK(CampaignDemo::start_kind(demo) == DemoStartKind::Save);
    demo.set_field(CampaignDemo::key_start, "nope");
    CHECK_THROWS(CampaignDemo::start_kind(demo));

    retroeng::DemoData other;
    CHECK(CampaignDemo::difficulty_of(other) == DifficultyLevel::Medium);
    other.set_field(CampaignDemo::key_difficulty, "High");
    CHECK(CampaignDemo::difficulty_of(other) == DifficultyLevel::High);
    other.set_field(CampaignDemo::key_difficulty, "Low");
    CHECK(CampaignDemo::difficulty_of(other) == DifficultyLevel::Low);
    other.set_field(CampaignDemo::key_difficulty, "hard");
    CHECK(CampaignDemo::difficulty_of(other) == DifficultyLevel::Medium);
}

/// Rows of a hand-written demo header: what refusal() reads.
retroeng::DemoData header_for(const GameData& data) {
    retroeng::DemoData demo;
    demo.set_field(CampaignDemo::key_game,
                   CampaignDemo::game_name(data.game()));
    demo.set_field(CampaignDemo::key_tick_rate, "60");
    demo.set_field(CampaignDemo::key_start, "mission");
    demo.set_field(CampaignDemo::key_build, CampaignDemo::build());
    demo.set_field(CampaignDemo::key_data, CampaignDemo::data_fingerprint(data));
    demo.set_field(
        CampaignDemo::key_mods,
        CampaignDemo::mods_field("", skynet::mods::ModContent::tables_from()));
    demo.set_field(CampaignDemo::key_blocks, "raw");
    return demo;
}

void real_refusal_tests(const GameData& data) {
    std::vector<std::string> warnings;

    retroeng::DemoData demo = header_for(data);
    CHECK(!CampaignDemo::refusal(demo, data, "", false, warnings).has_value());
    CHECK(warnings.empty());

    demo.set_field(CampaignDemo::key_game, "FutureShock");
    const std::optional<std::string> game =
        CampaignDemo::refusal(demo, data, "", false, warnings);
    CHECK(game.has_value());
    if (game) {
        CHECK(game->find("the demo is of FutureShock") == 0);
    }

    demo = header_for(data);
    demo.set_field(CampaignDemo::key_tick_rate, "30");
    const std::optional<std::string> rate =
        CampaignDemo::refusal(demo, data, "", false, warnings);
    CHECK(rate.has_value());
    if (rate) {
        CHECK(rate->find("the demo ticks at 30") == 0);
    }

    demo = header_for(data);
    demo.set_field(CampaignDemo::key_start, "nope");
    const std::optional<std::string> start =
        CampaignDemo::refusal(demo, data, "", false, warnings);
    CHECK(start.has_value());
    if (start) {
        CHECK_EQ(std::string("unknown start 'nope'"), *start);
    }

    // The ones that only warn: another build, other data, other mods, other
    // map collision.
    demo = header_for(data);
    demo.set_field(CampaignDemo::key_build, "1.0");
    demo.set_field(CampaignDemo::key_data, "nope");
    demo.set_field(CampaignDemo::key_mods, "a=1");
    demo.set_field(CampaignDemo::key_blocks, "baked");
    warnings.clear();
    CHECK(!CampaignDemo::refusal(demo, data, "", false, warnings).has_value());
    CHECK_EQ(std::size_t{4}, warnings.size());
    if (warnings.size() == 4) {
        CHECK_EQ(std::string("recorded by build 1.0, this is ") +
                     CampaignDemo::build(),
                 warnings[0]);
        CHECK_EQ(std::string("recorded on other game data"), warnings[1]);
        CHECK_EQ(std::string("recorded with mods [a=1], now []"), warnings[2]);
        CHECK_EQ(std::string("recorded with baked map collision, now raw"),
                 warnings[3]);
    }
}

void real_difficulty_event(GameData& data) {
    HeadlessCampaign game(data);
    retroeng::commands::CommandRegistry commands;
    CHECK(game.session().difficulty() == Difficulty::medium);

    CampaignDemo::apply(game.session(), "!difficulty High", commands);
    CHECK(game.session().difficulty() == Difficulty::high);
    CampaignDemo::apply(game.session(), "!difficulty Low", commands);
    CHECK(game.session().difficulty() == Difficulty::low);

    // Not a level: the line goes to the console, the difficulty stays.
    CampaignDemo::apply(game.session(), "!difficulty hard", commands);
    CHECK(game.session().difficulty() == Difficulty::low);
}

/// Two fresh sessions put at the same mission start are in step; a tick moves
/// them.
void real_session_hash(GameData& data) {
    GameSession first(data);
    GameSession second(data);
    const std::optional<skynet::missions::Mission> mission =
        first.table().by_number(1);
    if (!mission) {
        return;
    }

    first.start_mission(*mission);
    second.start_mission(*mission);
    CHECK_EQ(SessionHash::fingerprint(first), SessionHash::fingerprint(second));

    const CampaignControls controls = CampaignControls::create();
    controls.tick(first, retroeng::TickInput{});
    CHECK(SessionHash::fingerprint(first) != SessionHash::fingerprint(second));

    std::array<std::uint32_t, SessionHash::component_count> hashes{};
    std::array<float, SessionHash::probe_count> probes{};
    SessionHash::compute(first, hashes, probes);
    CHECK_EQ(first.player().position.x, probes[0]);
    CHECK_EQ(first.player().position.y, probes[1]);
    CHECK_EQ(first.player().position.z, probes[2]);
    CHECK_EQ(first.player().yaw, probes[3]);
    CHECK_EQ(first.soldier().health, probes[4]);
    CHECK_EQ(first.soldier().armour, probes[5]);
}

/// A mission recording plays back tick for tick and lands in the same state.
void real_mission_recording(GameData& data) {
    TempDir folder;
    HeadlessCampaign game(data);
    if (!game.session().table().by_number(1)) {
        return;
    }

    const std::string path = retroeng::path_join(folder.path(), "run");
    CampaignRecorder* recorder = game.record_mission(1, std::nullopt, path);
    CHECK(recorder != nullptr);
    CHECK(recorder->path() == path);
    CHECK_EQ(0, recorder->ticks());

    const int forward = game.controls().forward;
    for (int i = 0; i < 40; ++i) {
        retroeng::TickInput input;
        if (i < 20) {
            input.down = retroeng::TickInput::bit(forward);
        }
        game.tick(recorder, input);
    }
    CHECK_EQ(40, recorder->ticks());

    const retroeng::DemoData& demo = recorder->demo();
    CHECK_EQ(std::string("mission"),
             demo.field(CampaignDemo::key_start).value_or(""));
    CHECK_EQ(std::string("1"),
             demo.field(CampaignDemo::key_mission).value_or(""));
    CHECK_EQ(std::size_t{6}, demo.hash_names.size());
    CHECK_EQ(std::size_t{6}, demo.probe_names.size());
    CHECK_EQ(1, demo.hash_interval);
    CHECK_EQ(40, demo.ticks());
    CHECK_EQ(40, demo.checks());
    CHECK(!demo.start.empty());

    const std::uint64_t recorded = SessionHash::fingerprint(game.session());
    recorder->save();
    CHECK(retroeng::file_exists(path));

    const retroeng::DemoData stored = retroeng::DemoFile::read(path);
    CHECK_EQ(40, stored.ticks());
    CHECK_EQ(40, stored.checks());

    const DemoRun run = HeadlessCampaign::play(data, stored);
    CHECK_EQ(40, run.ticks);
    CHECK(!run.desync.has_value());
    CHECK_EQ(recorded, run.fingerprint);
    CHECK(run.warnings.empty());

    // The recorded demo also plays to the end when a desync were found.
    CHECK_EQ(40, HeadlessCampaign::play(data, stored, true).ticks);

    // --benchmark: the same ticks, no check made, no desync.
    HeadlessCampaign bench(data);
    CampaignDemo::begin(bench.session(), stored);
    CampaignPlayback unchecked(stored, bench.controls(),
                               skynet::demos::DemoChecks::Off);
    while (!unchecked.done()) {
        CHECK(unchecked.step(bench.session(),
                             [&bench](const std::string& text) {
                                 CampaignDemo::apply(bench.session(), text,
                                                     bench.commands());
                             }) == nullptr);
    }
    CHECK_EQ(40, unchecked.cursor().tick);
    CHECK_EQ(0, unchecked.cursor().checked);
    CHECK_EQ(recorded, SessionHash::fingerprint(bench.session()));
}

/// A save's recording starts from the save and plays back the same way.
void real_save_recording(GameData& data) {
    TempDir folder;
    SaveGame save;
    {
        HeadlessCampaign source(data);
        if (!source.session().table().by_number(1)) {
            return;
        }
        CampaignRecorder* recorder = source.record_mission(
            1, std::nullopt, retroeng::path_join(folder.path(), "source"));
        for (int i = 0; i < 10; ++i) {
            source.tick(recorder, retroeng::TickInput{});
        }
        if (!source.session().can_save()) {
            return;
        }
        save = source.session().capture(
            skynet::campaign::unix_epoch_ticks);
    }

    HeadlessCampaign game(data);
    const std::string path = retroeng::path_join(folder.path(), "save-run");
    CampaignRecorder* recorder =
        game.record_save(save, path, DifficultyLevel::High);
    CHECK(recorder != nullptr);
    CHECK_EQ(std::string("save"),
             recorder->demo().field(CampaignDemo::key_start).value_or(""));
    CHECK_EQ(save.mission,
             std::stoi(recorder->demo()
                           .field(CampaignDemo::key_mission)
                           .value_or("0")));

    for (int i = 0; i < 12; ++i) {
        game.tick(recorder, retroeng::TickInput{});
    }
    const std::uint64_t recorded = SessionHash::fingerprint(game.session());
    recorder->save();

    const retroeng::DemoData stored = retroeng::DemoFile::read(path);
    CHECK_EQ(12, stored.ticks());
    const DemoRun run = HeadlessCampaign::play(data, stored);
    CHECK_EQ(12, run.ticks);
    CHECK(!run.desync.has_value());
    CHECK_EQ(recorded, run.fingerprint);
}

/// --rehash: a demo whose checks a gameplay change made stale is played on its
/// inputs, written again with today's checks, and plays with no desync.
void real_rehash(GameData& data) {
    TempDir folder;
    HeadlessCampaign game(data);
    if (!game.session().table().by_number(1)) {
        return;
    }

    const std::string path = retroeng::path_join(folder.path(), "stale");
    CampaignRecorder* recorder = game.record_mission(1, std::nullopt, path);
    const int forward = game.controls().forward;
    for (int i = 0; i < 30; ++i) {
        retroeng::TickInput input;
        if (i < 15) {
            input.down = retroeng::TickInput::bit(forward);
        }
        game.tick(recorder, input);
    }
    recorder->save();

    // The simulated change: every check from tick 5 on no longer matches.
    retroeng::DemoData stale = retroeng::DemoFile::read(path);
    const std::size_t words = stale.hash_names.size();
    for (std::size_t i = 5 * words; i < stale.hashes.size(); ++i) {
        stale.hashes[i] ^= 0x5a5a5a5au;
    }
    retroeng::DemoFile::write(path, stale);
    const DemoRun before = HeadlessCampaign::play(data, stale);
    CHECK(before.desync.has_value());
    CHECK_EQ(5, before.desync ? before.desync->tick : -1);

    HeadlessCampaign replay(data);
    CampaignDemo::begin(replay.session(), stale);
    CampaignPlayback rehash(stale, replay.controls(),
                            skynet::demos::DemoChecks::Rehash);
    while (!rehash.done()) {
        CHECK(rehash.step(replay.session(),
                          [&replay](const std::string& text) {
                              CampaignDemo::apply(replay.session(), text,
                                                  replay.commands());
                          }) == nullptr);
    }
    const retroeng::DemoData fresh = rehash.rehashed();
    CHECK_EQ(30, fresh.checks());
    CHECK(fresh.fields == stale.fields);
    CHECK(fresh.actions == stale.actions);
    CHECK(fresh.start == stale.start);
    CHECK_EQ(stale.inputs.size(), fresh.inputs.size());
    CHECK_EQ(stale.events.size(), fresh.events.size());

    // Written in place, the stale file kept beside it (.old, then .old2).
    CHECK_EQ(path + ".old", CampaignDemo::keep_old(path));
    retroeng::DemoFile::write(path, fresh);
    const DemoRun after =
        HeadlessCampaign::play(data, retroeng::DemoFile::read(path));
    CHECK_EQ(30, after.ticks);
    CHECK(!after.desync.has_value());
    CHECK(retroeng::file_exists(path + ".old"));
    CHECK_EQ(path + ".old2", CampaignDemo::keep_old(path));
}

}  // namespace

TEST_SUITE("demos") {

TEST_CASE("demos: session hash names") {
    session_hash_names();
}

TEST_CASE("demos: demo paths") {
    demo_paths();
}

TEST_CASE("demos: demo lines") {
    demo_lines();
}

TEST_CASE("demos: demo start kind and difficulty") {
    demo_start_kind_and_difficulty();
}

TEST_CASE("demos: game data") {

    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    real_refusal_tests(*data);
    real_difficulty_event(*data);
    real_session_hash(*data);
    real_mission_recording(*data);
    real_save_recording(*data);
    real_rehash(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
