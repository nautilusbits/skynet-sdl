// Net: the protocol's shared helpers, the game's settings and options, the
// item layout and the ban list.

#include "support/test_support.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "retroeng/render/bitmap_font.h"
#include "formats/game_data.h"
#include "gameplay/campaign/soldier.h"
#include "net/ban_list.h"
#include "net/dm_dedicated.h"
#include "net/dm_dedicated_runner.h"
#include "net/dm_headless.h"
#include "net/bot_brain.h"
#include "gameplay/navigation/nav_agents.h"
#include "world/navigation/nav_mesh.h"
#include "net/body_block.h"
#include "ui/hud/dm_hud.h"
#include "net/dm_arena.h"
#include "net/dm_avatar.h"
#include "net/dm_item_layout.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"
#include "net/dm_server.h"
#include "net/motion_detector.h"
#include "net/dm_state.h"

namespace skynet_tests {

using namespace skynet::net;
using retroeng::render::RectF;
using skynet::hud::BoardLayout;
using skynet::hud::DmHudLayout;
using skynet::hud::RoundEndLayout;

namespace formats = skynet::formats;

namespace {

std::string hex(const std::uint8_t* bytes, std::size_t size) {
    static const char* digits = "0123456789abcdef";
    std::string text;
    for (std::size_t i = 0; i < size; ++i) {
        text.push_back(digits[bytes[i] >> 4]);
        text.push_back(digits[bytes[i] & 0x0F]);
    }
    return text;
}

template <std::size_t N>
std::string hex(const std::array<std::uint8_t, N>& bytes) {
    return hex(bytes.data(), bytes.size());
}

bool near(double expected, double actual, double tolerance = 1e-5) {
    return std::fabs(expected - actual) <= tolerance;
}

bool near_vec(const retroeng::Vec3& expected, const retroeng::Vec3& actual,
              float tolerance = 1e-4f) {
    return std::fabs(expected.x - actual.x) <= tolerance &&
           std::fabs(expected.y - actual.y) <= tolerance &&
           std::fabs(expected.z - actual.z) <= tolerance;
}

/// One sprite of a synthetic map: its DOS position and sprite index.
struct MapSprite {
    int x = 0;
    int y = 0;
    int z = 0;
    int index = 0;
};

/// A one-row map whose grid cells point at one sprite each, chained in order
/// (the same shape player_start_tests builds).
Bytes build_sprite_map(const std::vector<MapSprite>& sprites) {
    const int width = std::max(1, static_cast<int>(sprites.size()));
    const auto body_start =
        static_cast<std::uint32_t>(skynet::formats::MapFile::grid_offset +
                                   width * 4);

    std::vector<std::uint32_t> offsets;
    auto at = body_start;
    for (std::size_t i = 0; i < sprites.size(); ++i) {
        offsets.push_back(at);
        at += 36;  // the variant-3 block
    }

    Bytes bytes;
    bytes.u32(0).u32(static_cast<std::uint32_t>(width)).u32(1)
        .u32(skynet::formats::MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.pad_to(skynet::formats::MapFile::defaults_head_offset).u32(0).zeros(4).u32(2);
    bytes.pad_to(skynet::formats::MapFile::grid_offset);
    for (int i = 0; i < width; ++i) {
        bytes.u32(i < static_cast<int>(sprites.size())
                      ? offsets[static_cast<std::size_t>(i)]
                      : 0);
    }

    for (std::size_t i = 0; i < sprites.size(); ++i) {
        const MapSprite& sprite = sprites[i];
        const std::uint32_t next =
            i + 1 < sprites.size() ? offsets[i + 1] : 0;
        const auto sub = static_cast<std::uint32_t>(
            bytes.size() + skynet::formats::MapFile::head_length);
        bytes.u32(next)
            .u32(0)
            .u32(static_cast<std::uint32_t>(sprite.x))
            .u32(static_cast<std::uint32_t>(sprite.y))
            .u32(static_cast<std::uint32_t>(sprite.z))
            .u8(3)
            .u32(sub)
            .u16(sprite.index)
            .u16(0)
            .u8(0)
            .u8(0)
            .u32(0)
            .u8(0);
    }

    return bytes;
}

DmArena server_test_arena() {
    DmArena arena;
    arena.map = 605;
    arena.spawns = {DmSpawn{Vec3{0.0f, 0.0f, 0.0f}, 0.0f},
                    DmSpawn{Vec3{10000.0f, 0.0f, 0.0f}, 1.0f},
                    DmSpawn{Vec3{0.0f, 0.0f, 10000.0f}, 2.0f}};
    arena.item_spots = {Vec3{100.0f, 0.0f, 100.0f},
                        Vec3{200.0f, 0.0f, 200.0f},
                        Vec3{300.0f, 0.0f, 300.0f}};
    return arena;
}

DmServer make_server(DmSettings settings = DmSettings{}, int humans = 2) {
    DmServer server(std::move(settings), 1);
    server.set_arena(server_test_arena());
    for (int id = 1; id <= humans; ++id) {
        server.add_human(id, "P" + std::to_string(id), DmClass::Human);
        server.level_ready(id);
    }
    return server;
}

// ---- bots ---------------------------------------------------------------

using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;

void add_quad(std::vector<Triangle>& into, const Vec3& a, const Vec3& b,
              const Vec3& c, const Vec3& d) {
    into.push_back(Triangle{a, b, c});
    into.push_back(Triangle{a, c, d});
}

/// A floor from -8000 to 8000.
std::vector<Triangle> bot_floor() {
    std::vector<Triangle> triangles;
    add_quad(triangles, Vec3{-8000.0f, 0.0f, -8000.0f},
             Vec3{8000.0f, 0.0f, -8000.0f},
             Vec3{8000.0f, 0.0f, 8000.0f},
             Vec3{-8000.0f, 0.0f, 8000.0f});
    return triangles;
}

/// A wall across -Z at z = -500 from x -400 to 400, 300 high.
void add_bot_wall(std::vector<Triangle>& triangles) {
    add_quad(triangles, Vec3{-400.0f, 0.0f, -500.0f},
             Vec3{400.0f, 0.0f, -500.0f},
             Vec3{400.0f, 300.0f, -500.0f},
             Vec3{-400.0f, 300.0f, -500.0f});
}

/// A test's world: the triangles bucketed, in a collision world.
struct BotTestWorld {
    TriangleGrid grid;
    CollisionWorld world;

    explicit BotTestWorld(std::vector<Triangle> triangles)
        : grid(std::move(triangles)) {
        world.add(grid);
    }
};

const skynet::weapons::WeaponTable& shipped_weapons() {
    static const skynet::weapons::WeaponTable table =
        skynet::weapons::WeaponTable::shipped();
    return table;
}

struct BotRecorder : BotOutput {
    struct Fired {
        float at;
        int weapon;
        Vec3 from;
        Vec3 dir;
    };

    std::vector<Fired> shots;
    std::vector<std::pair<int, float>> hits;
    std::vector<int> pickups;
    float now = 0.0f;
    DmServer* server = nullptr;

    void pose(int id, const Vec3& feet, float yaw, float pitch,
              int flags) override {
        if (server != nullptr) {
            server->pose(id, feet, yaw, pitch, flags);
        }
    }

    void fire(int id, int weapon, const Vec3& from,
              const Vec3& dir) override {
        (void)id;
        shots.push_back(Fired{now, weapon, from, dir});
    }

    void hit(int id, int victim, float points, int weapon) override {
        (void)id;
        (void)weapon;
        hits.push_back({victim, points});
    }

    void self_hit(int id, float points, int weapon) override {
        (void)id;
        (void)points;
        (void)weapon;
    }

    void pickup(int id, int key) override {
        (void)id;
        pickups.push_back(key);
    }
};

/// A server with a bot (-1) at the origin facing -Z and humans at the given
/// feet.
struct BotSetup {
    BotTestWorld world;
    DmServer server;
    std::mt19937 rng{7};
    BotRecorder out;
    std::unique_ptr<BotBrain> bot;

    BotSetup(std::vector<Triangle> triangles, int skill,
             const std::vector<Vec3>& humans,
             const DmSettings& settings = DmSettings{})
        : world(std::move(triangles)), server(settings, 1) {
        for (std::size_t i = 0; i < humans.size(); ++i) {
            DmPlayer* human = server.add_human(
                static_cast<int>(2 + i), "H" + std::to_string(i),
                DmClass::Human);
            human->alive = true;
            human->position = humans[i];
        }

        DmPlayer* player = server.add_bot(DmClass::Human);
        player->alive = true;
        bot = std::make_unique<BotBrain>(player->id, skill, world.world,
                                         shipped_weapons(), rng);
        bot->spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);
        out.server = &server;
    }
};

constexpr float bot_dt = 1.0f / 60.0f;

void run_bot(BotSetup& setup, float seconds) {
    for (float t = 0.0f; t < seconds; t += bot_dt) {
        setup.out.now += bot_dt;
        setup.server.update(bot_dt);
        setup.bot->step(bot_dt, setup.server, setup.out);
        setup.bot->step_shots(bot_dt, setup.server, setup.out);
    }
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

/// A dedicated server on a real map: it serves, its console answers, its
/// round's end turns the rotation over.
void dedicated_server_tests() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<formats::GameData> data =
        formats::GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    IpAddress loopback;
    CHECK(IpAddress::try_parse("127.0.0.1", loopback));

    ServerConfig config;
    config.name = "TEST DEDICATED";
    config.port = 0;               // any free port
    config.bind = loopback;        // no firewall prompt for the test
    config.ban_file = "";
    config.log_file = "";
    config.discovery = false;
    config.record_demos = false;
    config.motd = "";
    config.intermission_seconds = 0.05;

    std::string error = "unset";
    const std::unique_ptr<DmDedicated> d =
        DmDedicated::start(*data, config, &error);
    CHECK(d != nullptr);
    CHECK_EQ(std::string(), error);
    if (!d) {
        return;
    }

    CHECK(d->port() > 0);
    CHECK_EQ(0, d->rounds());
    CHECK_EQ(0, d->rotations());
    CHECK_EQ(0, d->joins());
    CHECK_EQ(0, d->rotation_index());
    CHECK(!d->arena().empty());
    CHECK(d->status().find("MAP.605") != std::string::npos);
    CHECK(d->status().find("(1/1)") != std::string::npos);
    CHECK(d->status().find("0/8 players + 0 bots") != std::string::npos);
    CHECK_EQ(std::string("no players"), d->players());
    CHECK_EQ(std::size_t{11}, DmDedicated::commands().size());
    CHECK(d->execute("help").find("commands: status") == 0);
    CHECK_EQ(std::string("say <text>"), d->execute("say"));
    CHECK_EQ(std::string("no human player 2"), d->execute("kick 2"));
    CHECK(d->execute("nonsense").find("unknown command 'nonsense'") == 0);

    // The clock moves and the level ticks.
    for (int i = 0; i < 10; ++i) {
        d->update(1.0 / 60.0);
    }
    CHECK(d->uptime() > 0.1);
    CHECK(d->intermission() == std::nullopt);

    // A bot is a player of the roster, listed as one.
    DmPlayer* bot = d->server().add_bot();
    CHECK(bot != nullptr);
    if (bot != nullptr) {
        bot->alive = false;  // no spawn needed for the roster's line
        CHECK(d->players().find(" bot") != std::string::npos);
    }

    // The round's end: the bookkeeping runs after the host's own handler, the
    // intermission is up, then the one-map rotation starts a new round.
    d->server().end_match("test over");
    CHECK_EQ(1, d->rounds());
    CHECK(d->intermission().has_value());
    for (int i = 0; i < 10 && d->intermission(); ++i) {
        d->update(0.05);
    }
    CHECK(!d->intermission().has_value());
    CHECK_EQ(0, d->rotations());
    CHECK(d->server().match_running());

    // The console's bans: an address out of the arena goes in the list and
    // comes out again (no ban file: nothing is written).
    CHECK_EQ(std::string("banned 203.0.113.7"),
             d->execute("ban 203.0.113.7 tests"));
    CHECK_EQ(std::size_t{1}, d->bans().entries().size());
    CHECK_EQ(std::string("unbanned 203.0.113.7"),
             d->execute("unban 203.0.113.7"));
    CHECK(d->bans().entries().empty());

    // A map name the data does not have changes nothing.
    const int before = d->rotation_index();
    CHECK(!d->change_map(999, &error));
    CHECK(!error.empty());
    CHECK_EQ(before, d->rotation_index());

    // Stopping is once; disposing after it is safe.
    d->stop("bye");
    CHECK(d->stopped());
    d->stop("again");
    const auto lines = d->lines().size();
    CHECK(lines > 0);
    CHECK(lines <= static_cast<std::size_t>(DmDedicated::log_lines));
}

/// The network front end: the command line it takes, split or parsed, and the
/// dedicated runner's own switch.
void headless_options_tests() {
    CHECK(DmHeadless::wants({"--host=MAP.605"}));
    CHECK(DmHeadless::wants({"--join", "127.0.0.1"}));
    CHECK(DmHeadless::wants({"--find=myserver"}));
    CHECK(!DmHeadless::wants({"--dedicated"}));
    CHECK(DmHeadless::headless({"--smoke"}));
    CHECK(DmHeadless::headless({"--headless"}));
    CHECK(!DmHeadless::headless({"--host=MAP.605"}));

    // The windowed game's split: the network options one way, the game's own
    // the other, --data and --offscreen in both.
    const DmHeadless::Split split = DmHeadless::split(
        {"--host", "MAP.605", "--bots", "2", "--fullscreen", "--data",
         "C:/x", "--offscreen"});
    CHECK_EQ((std::vector<std::string>{"--host", "MAP.605", "--bots", "2",
                                       "--data", "C:/x", "--offscreen"}),
             split.net);
    CHECK_EQ((std::vector<std::string>{"--fullscreen", "--data", "C:/x",
                                       "--offscreen"}),
             split.game);

    std::string error = "unset";
    std::optional<DmRunOptions> o = DmHeadless::parse(
        {"--host", "MAP.605", "--bots", "20", "--bot-skill", "9", "--time",
         "-5", "--quit-after", "1.5", "--classes", "dos", "--avatar", "7",
         "--bind", "127.0.0.1", "--no-discovery", "--goal", "kills",
         "--frags", "12", "--password", "s3cret"},
        error);
    CHECK(error.empty());
    CHECK(o.has_value());
    if (o) {
        CHECK_EQ(605, *o->host_map);
        CHECK_EQ(12, o->bots);              // clamped
        CHECK_EQ(2, o->bot_skill);          // clamped
        CHECK_EQ(0, o->time_limit_minutes);  // clamped
        CHECK(o->quit_after == 1.5);
        CHECK(o->classes == DmClassRules::Dos);
        CHECK_EQ(7, o->avatar);
        CHECK(o->cls == DmClass::Terminator);  // avatar 7 is a machine
        CHECK(o->bind.has_value());
        CHECK(!o->discovery);
        CHECK(o->goal == DmGoal::Kills);
        CHECK_EQ(12, *o->goal_limit);
        CHECK(o->password == std::string("s3cret"));
        CHECK(o->host_policy().password_key.has_value());
    }

    o = DmHeadless::parse({"--join=192.168.0.5:27016"}, error);
    CHECK(error.empty());
    CHECK(o.has_value());
    if (o) {
        CHECK(o->join_host == std::optional<std::string>("192.168.0.5"));
        CHECK_EQ(27016, o->port);
    }

    o = DmHeadless::parse({"--join", "example.org"}, error);
    CHECK(o.has_value());
    if (o) {
        CHECK(o->join_host == std::optional<std::string>("example.org"));
        CHECK_EQ(DmProtocol::default_port, o->port);
    }

    // --smoke brings its own time limit; the dedicated smoke is its own flag.
    o = DmHeadless::parse({"--host", "MAP.605", "--smoke"}, error);
    CHECK(o.has_value());
    if (o) {
        CHECK(o->smoke);
        CHECK(!o->smoke_dedicated);
        CHECK(o->quit_after == 30.0);
    }

    o = DmHeadless::parse({"--join", "127.0.0.1", "--smoke=dedicated"}, error);
    CHECK(o.has_value());
    if (o) {
        CHECK(o->smoke);
        CHECK(o->smoke_dedicated);
    }

    // The command line's refusals.
    CHECK(!DmHeadless::parse({"--host", "nope"}, error));
    CHECK(error.find("--host takes") == 0);
    CHECK(!DmHeadless::parse({"--bogus"}, error));
    CHECK(error.find("Unknown option") == 0);
    CHECK(!DmHeadless::parse({}, error));
    CHECK(error == "--host, --join or --find is needed");
    CHECK(!DmHeadless::parse({"--find", "x"}, error));
    CHECK(error.find("--master") != std::string::npos);
    CHECK(!DmHeadless::parse({"--host", "MAP.605", "--avatar", "14"}, error));
    CHECK(!DmHeadless::parse({"--host", "MAP.605", "--quit-after", "nan"},
                             error));
    CHECK(!DmHeadless::parse(
        {"--join", "127.0.0.1", "--port", "0"}, error));

    // The dedicated runner's switch and its SDL report.
    CHECK(DmDedicatedRunner::wants({"--dedicated"}));
    CHECK(DmDedicatedRunner::wants({"--password-hash=abc"}));
    CHECK(!DmDedicatedRunner::wants({"--host=MAP.605"}));
    CHECK(!DmDedicatedRunner::sdl_state().empty());
}

}  // namespace

TEST_SUITE("net") {

TEST_CASE("net: all") {
    // ---- DmSettings ---------------------------------------------------------
    CHECK_EQ(10000, DmSettings::default_limit(DmGoal::Points));
    CHECK_EQ(10, DmSettings::default_limit(DmGoal::Kills));
    CHECK_EQ(10, DmSettings::default_limit(DmGoal::Lives));
    CHECK_EQ(5, DmSettings::default_limit(DmGoal::Time));

    CHECK(DmSettings::parse_goal("time") == DmGoal::Time);
    CHECK(DmSettings::parse_goal("  POINTS ") == DmGoal::Points);
    CHECK(DmSettings::parse_goal("Lives") == DmGoal::Lives);
    CHECK(DmSettings::parse_goal("kills") == DmGoal::Kills);
    CHECK(DmSettings::parse_goal("frags") == DmGoal::Kills);

    {
        DmSettings settings;
        CHECK_EQ(std::string("SKYNET"), settings.server_name);
        CHECK_EQ(605, settings.map);
        CHECK(settings.goal == DmGoal::Kills);
        CHECK(settings.replenish);
        CHECK(settings.classes == DmClassRules::Balanced);
        CHECK_EQ(500, settings.scoring_kill);
        CHECK_EQ(400, settings.scoring_death);
        CHECK_EQ(100, settings.scoring_hit);
    }

    {
        DmSettings settings;
        settings.goal = DmGoal::Time;
        settings.goal_limit = 5;
        CHECK(near(300.0, settings.round_seconds()));
    }
    {
        DmSettings settings;
        settings.time_limit_minutes = 3;
        CHECK(near(180.0, settings.round_seconds()));
    }
    {
        // The shorter of the TIME goal and the box.
        DmSettings settings;
        settings.goal = DmGoal::Time;
        settings.goal_limit = 5;
        settings.time_limit_minutes = 3;
        CHECK(near(180.0, settings.round_seconds()));
    }
    {
        DmSettings settings;
        settings.goal = DmGoal::Points;
        CHECK(near(0.0, settings.round_seconds()));
        CHECK_EQ(0, settings.frag_limit());
    }
    {
        DmSettings settings;
        settings.goal = DmGoal::Kills;
        settings.goal_limit = 10;
        CHECK_EQ(10, settings.frag_limit());
    }

    {
        formats::NetLevel level;
        level.name = "ARENA";
        level.map = 605;
        level.max_players = 8;
        level.time_setting = "day";
        level.goal = "Time";
        level.scoring_kill = 700;
        level.scoring_death = 300;
        level.scoring_hit = 110;
        level.items = {{"health", 3}};
        level.replenish = false;

        const DmSettings settings = DmSettings::from(level, "HOST");
        CHECK_EQ(std::string("HOST"), settings.server_name);
        CHECK_EQ(605, settings.map);
        CHECK_EQ(std::string("ARENA"), settings.arena);
        CHECK_EQ(8, settings.max_players);
        CHECK(settings.goal == DmGoal::Time);
        CHECK_EQ(700, settings.scoring_kill);
        CHECK_EQ(300, settings.scoring_death);
        CHECK_EQ(110, settings.scoring_hit);
        CHECK_EQ(3, settings.items.at("health"));
        CHECK(!settings.replenish);
        CHECK_EQ(std::string("day"), settings.time_setting);
    }

    // ---- DmRunOptions -------------------------------------------------------
    {
        formats::NetLevel level;
        level.name = "ARENA";
        level.map = 605;
        level.max_players = 8;
        level.replenish = true;
        level.items = {{"health", 3}};
        level.goal = "time";

        DmRunOptions options;
        options.name = "  Bob \x01";
        options.time_limit_minutes = 4;
        options.bots = 2;
        options.bot_skill = 2;
        options.cheats = true;
        options.classes = DmClassRules::Dos;

        const DmSettings settings = options.settings_for(level);
        CHECK_EQ(std::string("Bob's game"), settings.server_name);
        // The level's goal, DOS's limit for it.
        CHECK(settings.goal == DmGoal::Time);
        CHECK_EQ(5, settings.goal_limit);
        CHECK_EQ(4, settings.time_limit_minutes);
        CHECK_EQ(2, settings.bots);
        CHECK_EQ(2, settings.bot_skill);
        CHECK(settings.cheats);
        CHECK(settings.classes == DmClassRules::Dos);
        CHECK_EQ(8, settings.max_players);
        CHECK(settings.replenish);
        CHECK_EQ(3, settings.items.at("health"));
    }
    {
        formats::NetLevel level;
        level.max_players = 8;
        level.replenish = true;
        level.items = {{"health", 3}};

        DmRunOptions options;
        options.goal = DmGoal::Kills;
        options.goal_limit = 0;
        options.max_players = 20;
        options.replenish = false;
        options.items = {{"lasers", 2}};

        const DmSettings settings = options.settings_for(level);
        CHECK(settings.goal == DmGoal::Kills);
        CHECK_EQ(0, settings.goal_limit);
        CHECK_EQ(20, settings.max_players);
        CHECK(!settings.replenish);
        CHECK_EQ(2, settings.items.at("lasers"));
        CHECK(settings.items.find("health") == settings.items.end());
    }

    {
        DmRunOptions options;
        CHECK(!options.host_policy().password_key.has_value());
        CHECK(near(0.0, options.host_policy().idle_seconds));

        options.password = "";
        CHECK(!options.host_policy().password_key.has_value());

        options.password = "secret";
        const DmHostPolicy policy = options.host_policy();
        CHECK(policy.password_key.has_value());
        if (policy.password_key) {
            CHECK_EQ(std::string(
                         "e48a459a1c6ac1b859c0774ecc1c3d69"
                         "5f5504bc0bc5f068908f7c6ae7f25345"),
                     hex(*policy.password_key));
        }
    }

    {
        DmSettings settings;
        CHECK_EQ(DmProtocol::max_peers, DmRunOptions::cap(settings));
        settings.max_players = 3;
        CHECK_EQ(3, DmRunOptions::cap(settings));
        settings.max_players = 20;
        CHECK_EQ(DmProtocol::max_peers, DmRunOptions::cap(settings));
    }

    // ---- DmProtocol ---------------------------------------------------------
    CHECK(DmProtocol::parse_rules("DOS") == DmClassRules::Dos);
    CHECK(DmProtocol::parse_rules(" Balanced ") == DmClassRules::Balanced);
    CHECK(!DmProtocol::parse_rules("hardcore").has_value());
    CHECK_EQ(std::string("DOS"), DmProtocol::rules_name(DmClassRules::Dos));
    CHECK_EQ(std::string("BALANCED"),
             DmProtocol::rules_name(DmClassRules::Balanced));

    CHECK(near(1.0, DmProtocol::speed_factor(DmClass::Human,
                                             DmClassRules::Balanced)));
    CHECK(near(1.0, DmProtocol::speed_factor(DmClass::Terminator,
                                             DmClassRules::Dos)));
    CHECK(near(0.9, DmProtocol::speed_factor(DmClass::Terminator,
                                             DmClassRules::Balanced)));

    CHECK_EQ(std::string("skynet"),
             DmProtocol::game_id(formats::GameKind::SkyNet));
    CHECK_EQ(std::string("shock"),
             DmProtocol::game_id(formats::GameKind::FutureShock));
    CHECK_EQ(std::string("SKYNET_DISCOVER_1"),
             std::string(DmProtocol::discovery_magic));

    // Flags: moving (1), firing (2), dead (4), vehicle (3-4), scanner (5).
    CHECK(DmProtocol::vehicle_of(0) == skynet::missions::VehicleMode::Foot);
    CHECK(DmProtocol::vehicle_of(DmProtocol::flag_moving) ==
          skynet::missions::VehicleMode::Foot);
    CHECK(DmProtocol::vehicle_of(1 << DmProtocol::vehicle_shift) ==
          skynet::missions::VehicleMode::Jeep);
    CHECK(DmProtocol::vehicle_of(2 << DmProtocol::vehicle_shift) ==
          skynet::missions::VehicleMode::Hk);
    CHECK(DmProtocol::vehicle_of(DmProtocol::flag_moving | (2 << 3)) ==
          skynet::missions::VehicleMode::Hk);

    CHECK_EQ(16, DmProtocol::max_name_length);
    CHECK_EQ(120, DmProtocol::max_chat_length);
    CHECK_EQ(27015, DmProtocol::default_port);
    CHECK_EQ(27016, DmProtocol::discovery_port);
    CHECK_EQ(16, DmProtocol::max_peers);

    // ---- clean_text ---------------------------------------------------------
    CHECK_EQ(std::string("Bob"), DmProtocol::clean_text("  \tBob\x01 ", 16));
    CHECK_EQ(std::string(""), DmProtocol::clean_text("", 16));
    CHECK_EQ(std::string(""), DmProtocol::clean_text("   \x01 ", 16));
    CHECK_EQ(std::string("abc"), DmProtocol::clean_text("abcdef", 3));
    // The cut is trimmed at the end.
    CHECK_EQ(std::string("ab"), DmProtocol::clean_text("ab cdef", 3));
    // U+202E (RIGHT-TO-LEFT OVERRIDE, E2 80 AE) is bad.
    CHECK_EQ(std::string("abc"), DmProtocol::clean_text("a\xE2\x80\xAE" "bc", 16));
    // A code point is never cut in half: "ééé" (6 bytes) at 2 keeps two.
    CHECK_EQ(std::string("\xC3\xA9\xC3\xA9"),
             DmProtocol::clean_text("\xC3\xA9\xC3\xA9\xC3\xA9", 2));
    CHECK_EQ(std::string(""), DmProtocol::clean_text("abc", 0));

    // ---- sane_pos -----------------------------------------------------------
    CHECK(DmProtocol::sane_pos(Vec3{0.0f, 0.0f, 0.0f}));
    CHECK(DmProtocol::sane_pos(
        Vec3{DmProtocol::world_bound, -DmProtocol::world_bound, 1.0f}));
    CHECK(!DmProtocol::sane_pos(Vec3{
        std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}));
    CHECK(!DmProtocol::sane_pos(Vec3{
        std::numeric_limits<float>::infinity(), 0.0f, 0.0f}));
    CHECK(!DmProtocol::sane_pos(
        Vec3{DmProtocol::world_bound + 1.0f, 0.0f, 0.0f}));

    // ---- password -----------------------------------------------------------
    {
        const std::array<std::uint8_t, 32> key =
            DmProtocol::password_key("secret");
        CHECK_EQ(std::string(
                     "e48a459a1c6ac1b859c0774ecc1c3d69"
                     "5f5504bc0bc5f068908f7c6ae7f25345"),
                 hex(key));

        const std::array<std::uint8_t, 16> nonce{
            0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
        const std::array<std::uint8_t, 32> proof = DmProtocol::password_proof(
            formats::ByteSpan(key.data(), key.size()),
            formats::ByteSpan(nonce.data(), nonce.size()));
        CHECK_EQ(std::string(
                     "5e3c86ce73db45ab675b25db3d585641"
                     "d522bc8a4ecfb0eab22e50f35cc9f69f"),
                 hex(proof));
        CHECK(DmProtocol::proof_matches(formats::ByteSpan(key.data(), key.size()),
                                        formats::ByteSpan(nonce.data(), nonce.size()),
                                        formats::ByteSpan(proof.data(), proof.size())));

        std::array<std::uint8_t, 32> wrong = proof;
        wrong[7] ^= 0x01;
        CHECK(!DmProtocol::proof_matches(
            formats::ByteSpan(key.data(), key.size()),
            formats::ByteSpan(nonce.data(), nonce.size()),
            formats::ByteSpan(wrong.data(), wrong.size())));

        const std::array<std::uint8_t, 32> other =
            DmProtocol::password_key("other");
        CHECK(!DmProtocol::proof_matches(
            formats::ByteSpan(other.data(), other.size()),
            formats::ByteSpan(nonce.data(), nonce.size()),
            formats::ByteSpan(proof.data(), proof.size())));

        // A proof of the wrong length is refused rather than read.
        CHECK(!DmProtocol::proof_matches(
            formats::ByteSpan(key.data(), key.size()),
            formats::ByteSpan(nonce.data(), nonce.size()),
            formats::ByteSpan(nonce.data(), nonce.size())));
    }

    // ---- rate limits and the item table -------------------------------------
    {
        const auto& limits = DmProtocol::limits();
        CHECK_EQ(std::size_t{10}, limits.size());
        CHECK(near(30.0, limits[static_cast<std::size_t>(DmProtocol::Limit::Pose)].rate));
        CHECK(near(15.0, limits[static_cast<std::size_t>(DmProtocol::Limit::Pose)].burst));
        CHECK(near(15000.0,
                   limits[static_cast<std::size_t>(DmProtocol::Limit::Damage)].rate));
        CHECK(near(60000.0,
                   limits[static_cast<std::size_t>(DmProtocol::Limit::Damage)].burst));
    }
    {
        const auto& items = DmProtocol::dos_items();
        CHECK_EQ(std::size_t{10}, items.size());
        CHECK_EQ(std::string_view("slugthrowers"), items[0].category);
        CHECK_EQ(std::size_t{4}, items[0].kinds.size());
        CHECK_EQ(29492, items[0].kinds[0].weight);
        CHECK_EQ(25612, items[0].kinds[0].sprite);
        CHECK_EQ(std::string_view("health"), items[9].category);
        CHECK_EQ(27399, items[9].kinds[3].sprite);
    }

    // ---- DmItemLayout -------------------------------------------------------
    {
        CHECK(DmItemLayout::spot_order(0).empty());
        CHECK_EQ(std::vector<int>{0}, DmItemLayout::spot_order(1));
        CHECK_EQ((std::vector<int>{0, 4, 1, 2, 3}),
                 DmItemLayout::spot_order(5));
        CHECK_EQ((std::vector<int>{0, 3, 7, 1, 2, 4, 5, 6, 8, 9}),
                 DmItemLayout::spot_order(10));
    }
    {
        // A category whose count exceeds its spots stops the layout.
        const std::vector<std::pair<int, int>> placed = DmItemLayout::lay(
            3, [](const std::string& category) {
                return category == "slugthrowers" ? 4 : 0;
            });
        CHECK_EQ(std::size_t{3}, placed.size());
        CHECK_EQ(0, placed[0].first);
        CHECK_EQ(25612, placed[0].second);
        CHECK_EQ(1, placed[1].first);
        CHECK_EQ(25736, placed[1].second);
        CHECK_EQ(2, placed[2].first);
        CHECK_EQ(25737, placed[2].second);
    }
    {
        // The first min(n, k) kinds, then the rest over the weights.
        const std::vector<std::pair<int, int>> placed = DmItemLayout::lay(
            12, [](const std::string& category) {
                return category == "armor" ? 10 : 0;
            });
        CHECK_EQ(std::size_t{10}, placed.size());
        const std::vector<int> order = DmItemLayout::spot_order(12);
        // Four kinds once, then the six over the weights: 0,0,0,1,1,2,3.
        for (std::size_t i = 0; i < placed.size(); ++i) {
            CHECK_EQ(order[i], placed[i].first);
        }
        CHECK_EQ(27392, placed[0].second);
        CHECK_EQ(27393, placed[1].second);
        CHECK_EQ(27394, placed[2].second);
        CHECK_EQ(27395, placed[3].second);
        CHECK_EQ(27392, placed[4].second);
        CHECK_EQ(27392, placed[5].second);
        CHECK_EQ(27393, placed[6].second);
        CHECK_EQ(27393, placed[7].second);
        CHECK_EQ(27394, placed[8].second);
        CHECK_EQ(27395, placed[9].second);
    }

    // ---- DmArena ------------------------------------------------------------
    {
        const int marker = skynet::formats::MapFile::marker_bank * 128;
        const Bytes bytes = build_sprite_map({
            {0, -16, 0, marker + 0},        // spawn set 0
            {0, -16, 100, marker + 1},      // its facing
            {100, -16, 0, marker + 10},     // spawn set 10
            {200, -16, 0, marker + 11},     // its facing (+X)
            {50, -60, 70, marker + 100},    // an item spot
            {5, -6, 7, marker + 101},       // jeep parking
            {8, -9, 10, marker + 102},      // HK parking
            {30, -40, 50, 42},              // an ordinary sprite: no spot
        });
        const std::optional<skynet::formats::MapFile> map =
            skynet::formats::MapFile::parse(
                skynet::formats::ByteSpan{bytes.data()});
        CHECK(map.has_value());
        if (map) {
            const DmArena arena = DmArena::from(*map, nullptr, 605);
            CHECK_EQ(605, arena.map);
            CHECK_EQ(std::size_t{2}, arena.spawns.size());
            if (arena.spawns.size() == 2) {
                // Marker Y + 0x10, in level axes; set 0 faces the marker 1
                // straight up the -Z axis, set 10 faces +X.
                CHECK(near_vec(Vec3{0.0f, 0.0f, 0.0f}, arena.spawns[0].feet));
                CHECK(near(0.0, arena.spawns[0].yaw));
                CHECK(near_vec(Vec3{100.0f, 0.0f, 0.0f},
                               arena.spawns[1].feet));
                CHECK(near(-3.14159265358979323846 / 2.0,
                           arena.spawns[1].yaw));
            }

            CHECK_EQ(std::size_t{1}, arena.item_spots.size());
            if (!arena.item_spots.empty()) {
                CHECK(near_vec(Vec3{50.0f, 60.0f, -70.0f},
                               arena.item_spots[0]));
            }
            CHECK_EQ(std::size_t{1}, arena.jeep_spots.size());
            if (!arena.jeep_spots.empty()) {
                CHECK(near_vec(Vec3{5.0f, 6.0f, -7.0f},
                               arena.jeep_spots[0]));
            }
            CHECK_EQ(std::size_t{1}, arena.hk_spots.size());
            if (!arena.hk_spots.empty()) {
                CHECK(near_vec(Vec3{8.0f, 9.0f, -10.0f}, arena.hk_spots[0]));
            }
        }
    }

    // ---- DmAvatar -----------------------------------------------------------
    {
        DmAvatar avatar(2, "BOB", DmClass::Human);
        CHECK_EQ(2, avatar.id);
        CHECK_EQ(std::string("BOB"), avatar.name);
        CHECK_EQ(1, avatar.avatar);
        CHECK(!avatar.alive());
        CHECK(!avatar.visible());
        CHECK(avatar.clip == DmAvatar::idle);
        CHECK_EQ(1, avatar.frame());
        CHECK_EQ(std::string("SOLDIER 1"), avatar.look().name());
        CHECK_EQ(1, DmAvatarTable::resolve(0, DmClass::Human));
        CHECK_EQ(DmAvatarTable::machine_soldier,
                 DmAvatarTable::resolve(0, DmClass::Terminator));

        // A pose from the controller places the body the first time.
        avatar.apply_pose(Vec3{0.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 0);
        CHECK(avatar.has_target());
        CHECK(near_vec(Vec3{0.0f, 0.0f, 0.0f}, avatar.position));

        avatar.spawn_at(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        CHECK(avatar.alive());

        // A non-finite pose is ignored: the last good target stands.
        avatar.apply_pose(Vec3{50.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 0);
        avatar.apply_pose(Vec3{std::numeric_limits<float>::quiet_NaN(), 0.0f,
                               0.0f},
                         0.0f, 0.0f, 0);
        avatar.step(1.0f);
        CHECK(near_vec(Vec3{50.0f, 0.0f, 0.0f}, avatar.position));
        avatar.spawn_at(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        CHECK(avatar.visible());
        CHECK(avatar.clip == DmAvatar::idle);
        CHECK(near_vec(Vec3{0.0f, 44.0f, 0.0f}, avatar.centre()));
        CHECK(near(40.0, avatar.radius()));

        // Moving closes on the pose at once with a large step and walks.
        avatar.apply_pose(Vec3{100.0f, 0.0f, 0.0f}, 0.5f, 0.0f,
                          DmProtocol::flag_moving);
        avatar.step(0.5f);
        CHECK(near_vec(Vec3{100.0f, 0.0f, 0.0f}, avatar.position));
        CHECK(near(0.5, avatar.yaw));
        CHECK(avatar.clip == DmAvatar::walk);

        // Standing still turns the walk back to the stance.
        avatar.apply_pose(Vec3{100.0f, 0.0f, 0.0f}, 0.5f, 0.0f, 0);
        avatar.step(0.2f);
        CHECK(avatar.clip == DmAvatar::idle);

        // The firing pose, then back to the stance when its clip ends.
        avatar.fired();
        CHECK(avatar.clip == DmAvatar::attack);
        for (int i = 0; i < 10; ++i) {
            avatar.step(0.1f);
        }
        CHECK(avatar.clip == DmAvatar::idle);

        // A hit while alive reaches the callback; zero and dead hits do not.
        float reported = 0.0f;
        int hits = 0;
        avatar.hit = [&](DmAvatar&, float points) {
            reported += points;
            ++hits;
        };
        avatar.take_damage(skynet::Damage{10.0f, skynet::DamageKind::Direct, {}, false});
        CHECK_EQ(1, hits);
        CHECK(near(10.0, reported));
        avatar.take_damage(skynet::Damage{0.0f, skynet::DamageKind::Direct, {}, false});
        CHECK_EQ(1, hits);

        // A vehicle is struck as its hull, about its middle.
        avatar.apply_pose(Vec3{200.0f, 0.0f, 0.0f}, 0.0f, 0.0f,
                          static_cast<int>(
                              skynet::missions::VehicleMode::Jeep)
                              << DmProtocol::vehicle_shift);
        avatar.step(0.5f);
        CHECK(avatar.vehicle() == skynet::missions::VehicleMode::Jeep);
        CHECK(near_vec(Vec3{200.0f, 55.0f, 0.0f}, avatar.centre()));
        CHECK(near(55.0, avatar.radius()));

        // The death clip lies for a while, then the body leaves.
        CHECK(avatar.die());
        CHECK(!avatar.alive());
        CHECK(avatar.clip == DmAvatar::death);
        CHECK(near(0.0, avatar.radius()));
        CHECK(avatar.visible());
        avatar.step(1.0f);
        CHECK(avatar.visible());
        avatar.step(2.0f);
        CHECK(!avatar.visible());
        avatar.take_damage(skynet::Damage{10.0f, skynet::DamageKind::Direct, {}, false});
        CHECK_EQ(1, hits);
        CHECK(!avatar.die());

        // A joiner who is not in the arena yet.
        DmAvatar waiting(3, "WAIT", DmClass::Human);
        waiting.set_alive(false, Vec3{}, 0.0f);
        CHECK(!waiting.alive());
        CHECK(!waiting.visible());
    }

    // ---- BodyBlock ----------------------------------------------------------
    {
        retroeng::physics::CollisionWorld world;
        retroeng::physics::SphereBody body =
            retroeng::physics::SphereBody::stack(BodyBlock::radius,
                                                 DmAvatar::height, 3);

        // A move into a body is pushed out to the touching distance.
        const std::vector<BodyBlock::Other> others{
            {Vec3{0.0f, 0.0f, 0.0f}, 0.0f}};
        CHECK(near_vec(
            Vec3{22.0f, 0.0f, 0.0f},
            BodyBlock::separate(Vec3{0.0f, 0.0f, 0.0f},
                                Vec3{10.0f, 0.0f, 0.0f}, others, world, body)));

        // Right on top: out along +X.
        CHECK(near_vec(
            Vec3{22.0f, 0.0f, 0.0f},
            BodyBlock::separate(Vec3{0.0f, 0.0f, 0.0f},
                                Vec3{1e-4f, 0.0f, 0.0f}, others, world, body)));

        // Far enough apart: no change.
        CHECK(near_vec(
            Vec3{30.0f, 0.0f, 0.0f},
            BodyBlock::separate(Vec3{0.0f, 0.0f, 0.0f},
                                Vec3{30.0f, 0.0f, 0.0f}, others, world, body)));

        // A body a full height above does not push.
        const std::vector<BodyBlock::Other> above{
            {Vec3{0.0f, DmAvatar::height + 1.0f, 0.0f}, 0.0f}};
        CHECK(near_vec(
            Vec3{10.0f, 0.0f, 0.0f},
            BodyBlock::separate(Vec3{0.0f, 0.0f, 0.0f},
                                Vec3{10.0f, 0.0f, 0.0f}, above, world, body)));

        // Two bodies with a wider half width touch farther out.
        const std::vector<BodyBlock::Other> wide{
            {Vec3{0.0f, 0.0f, 0.0f}, 10.0f}};
        const Vec3 pushed = BodyBlock::separate(
            Vec3{0.0f, 0.0f, 0.0f}, Vec3{5.0f, 0.0f, 0.0f}, wide, world, body);
        CHECK(near(32.0, std::hypot(pushed.x, pushed.z)));
    }

    // ---- MotionDetector -----------------------------------------------------
    {
        // The marks: an orthographic view 1000 units across, the eye at the
        // origin; the marked point is 50 above the feet.
        const Mat4 projection = Mat4::create_scale(0.001f);
        DmAvatar bob(1, "bob", DmClass::Human);
        bob.spawn_at(Vec3{0.0f, 0.0f, 100.0f}, 0.0f);
        const std::vector<const DmAvatar*> one{&bob};
        const std::vector<DetectorMark> marks = MotionDetector::marks(
            one, Vec3{}, projection, 320.0f, 200.0f, 200.0f);
        CHECK_EQ(std::size_t{1}, marks.size());
        CHECK(near(160.0, marks[0].at.x, 0.5));
        CHECK(near(95.0, marks[0].at.y, 0.5));
        CHECK(near(std::hypot(50.0, 100.0), marks[0].distance, 0.01));
        CHECK_EQ(std::string("BOB"), marks[0].name);
        CHECK(!marks[0].dead);

        // Out of range, out of the viewport, and not in the arena: no mark.
        DmAvatar far_away(2, "FAR", DmClass::Human);
        far_away.spawn_at(Vec3{0.0f, 0.0f, 2600.0f}, 0.0f);
        CHECK(MotionDetector::marks({&far_away}, Vec3{}, projection, 320.0f,
                                    200.0f, 200.0f)
                  .empty());
        DmAvatar aside(3, "SIDE", DmClass::Human);
        aside.spawn_at(Vec3{2000.0f, 0.0f, 100.0f}, 0.0f);
        CHECK(MotionDetector::marks({&aside}, Vec3{}, projection, 320.0f,
                                    200.0f, 200.0f)
                  .empty());
        DmAvatar waiting(4, "WAIT", DmClass::Human);
        CHECK(MotionDetector::marks({&waiting}, Vec3{}, projection, 320.0f,
                                    200.0f, 200.0f)
                  .empty());

        // A death still marks while the body lies there, flagged dead.
        CHECK(bob.die());
        const std::vector<DetectorMark> dead = MotionDetector::marks(
            one, Vec3{}, projection, 320.0f, 200.0f, 200.0f);
        CHECK_EQ(std::size_t{1}, dead.size());
        CHECK(dead[0].dead);
        bob.step(DmAvatar::hide_after_death + 0.1f);
        CHECK(MotionDetector::marks(one, Vec3{}, projection, 320.0f, 200.0f,
                                    200.0f)
                  .empty());

        // The read-out: whole metres; and the flash is lit 4 frames of 8.
        CHECK_EQ(std::string("0M"), MotionDetector::range(0.0f));
        CHECK_EQ(std::string("0M"), MotionDetector::range(39.0f));
        CHECK_EQ(std::string("1M"), MotionDetector::range(40.0f));
        CHECK_EQ(std::string("3M"), MotionDetector::range(130.0f));
        CHECK_EQ(std::string("62M"), MotionDetector::range(2500.0f));
        const Vec2 crosshair{160.0f, 100.0f};
        CHECK(MotionDetector::flashes(crosshair, crosshair, 320.0f, 200.0f, 0.0));
        CHECK(MotionDetector::flashes(crosshair, crosshair, 320.0f, 200.0f,
                                      1.0 / 60.0));
        CHECK(!MotionDetector::flashes(crosshair, crosshair, 320.0f, 200.0f,
                                       4.0 / 60.0));
        CHECK(MotionDetector::flashes(crosshair, crosshair, 320.0f, 200.0f,
                                      8.0 / 60.0));
        CHECK(MotionDetector::flashes(Vec2{179.0f, 120.0f}, crosshair, 320.0f,
                                      200.0f, 0.0));
        CHECK(!MotionDetector::flashes(Vec2{180.0f, 100.0f}, crosshair, 320.0f,
                                       200.0f, 0.0));
        CHECK(!MotionDetector::flashes(Vec2{160.0f, 121.0f}, crosshair, 320.0f,
                                       200.0f, 0.0));
    }
    {
        // The scanner's plot: ahead is -Z, right +X; the holder at (39, 32).
        DmAvatar front(1, "front", DmClass::Human);
        front.spawn_at(Vec3{0.0f, 0.0f, -1000.0f}, 0.0f);
        front.apply_pose(Vec3{0.0f, 0.0f, -1000.0f}, 0.0f, 0.0f,
                         DmProtocol::flag_moving);
        DmAvatar side(2, "side", DmClass::Human);
        side.spawn_at(Vec3{1000.0f, 0.0f, -1000.0f}, 0.0f);
        side.apply_pose(Vec3{1000.0f, 0.0f, -1000.0f}, 0.0f, 0.0f,
                        DmProtocol::flag_moving);
        DmAvatar behind(3, "behind", DmClass::Human);
        behind.spawn_at(Vec3{0.0f, 0.0f, 2000.0f}, 0.0f);
        behind.apply_pose(Vec3{0.0f, 0.0f, 2000.0f}, 0.0f, 0.0f,
                          DmProtocol::flag_moving);

        // A standing human is not a mover; a machine is always one.
        DmAvatar standing(4, "still", DmClass::Human);
        standing.spawn_at(Vec3{0.0f, 0.0f, -500.0f}, 0.0f);
        DmAvatar machine(5, "machine", DmClass::Terminator);
        machine.spawn_at(Vec3{0.0f, 0.0f, -500.0f}, 0.0f);

        const std::vector<const DmAvatar*> all{&front, &side, &behind,
                                               &standing, &machine};
        const ScannerPlot plot = MotionDetector::scan(all, Vec3{}, 0.0f);
        CHECK_EQ(std::size_t{3}, plot.blips.size());
        CHECK((ScannerPoint{39, 25} == plot.blips[0].at));
        CHECK((ScannerPoint{47, 25} == plot.blips[1].at));
        CHECK(!plot.blips[1].target);
        // The machine stands nearer the line ahead than the body at -1000,
        // so it is the target (the nearest of the most central).
        CHECK((ScannerPoint{39, 28} == plot.blips[2].at));
        CHECK(plot.blips[2].target);
        CHECK(!plot.blips[0].target);
        CHECK(plot.target.has_value());
        CHECK_EQ(std::string("MACHINE"), *plot.target);

        // Turned a quarter to the left, the body at -Z is to the right of the
        // holder (a blip, not the target) and one at -X is straight ahead.
        const ScannerPlot turned =
            MotionDetector::scan({&front}, Vec3{}, 3.14159265f / 2.0f);
        CHECK_EQ(std::size_t{1}, turned.blips.size());
        CHECK((ScannerPoint{47, 32} == turned.blips[0].at));
        CHECK(!turned.blips[0].target);
        CHECK(!turned.target.has_value());
        DmAvatar left(6, "left", DmClass::Human);
        left.spawn_at(Vec3{-1000.0f, 0.0f, 0.0f}, 0.0f);
        left.apply_pose(Vec3{-1000.0f, 0.0f, 0.0f}, 0.0f, 0.0f,
                        DmProtocol::flag_moving);
        const ScannerPlot quarter =
            MotionDetector::scan({&left}, Vec3{}, 3.14159265f / 2.0f);
        CHECK_EQ(std::size_t{1}, quarter.blips.size());
        CHECK((ScannerPoint{39, 25} == quarter.blips[0].at));
        CHECK(quarter.blips[0].target);
        CHECK(quarter.target.has_value());
        CHECK_EQ(std::string("LEFT"), *quarter.target);

        // A dead body leaves the plot.
        front.die();
        const ScannerPlot dead =
            MotionDetector::scan({&front}, Vec3{}, 0.0f);
        CHECK(dead.blips.empty());
    }
    {
        // The sweep runs a cycle at a time; putting the scanner down resets it.
        ScannerSweep sweep;
        CHECK(sweep.tick(0.0f));
        CHECK(!sweep.tick(0.1f));
        CHECK(!sweep.tick(0.1f));
        CHECK(sweep.tick(0.2f));
        CHECK(!sweep.tick(0.3f));
        CHECK(sweep.tick(0.1f));
        sweep.reset();
        CHECK(sweep.tick(0.05f));

        DmAvatar holder(1, "holder", DmClass::Human);
        holder.spawn_at(Vec3{}, 0.0f);
        holder.apply_pose(Vec3{}, 0.0f, 0.0f, DmProtocol::flag_scanner);
        DmAvatar other(2, "other", DmClass::Human);
        other.spawn_at(Vec3{}, 0.0f);
        const std::vector<const DmAvatar*> avatars{&holder, &other};

        ScannerBeeps beeps;
        const std::vector<const DmAvatar*> first = beeps.tick(avatars, 0.0f);
        CHECK_EQ(std::size_t{1}, first.size());
        CHECK(first[0] == &holder);
        CHECK(beeps.tick(avatars, 0.01f).empty());
        CHECK(beeps.tick(avatars, 0.2f).empty());
        const std::vector<const DmAvatar*> again = beeps.tick(avatars, 0.2f);
        CHECK_EQ(std::size_t{1}, again.size());
        CHECK(again[0] == &holder);

        // Put away: nothing beeps, and the next one starts over.
        holder.apply_pose(Vec3{}, 0.0f, 0.0f, 0);
        CHECK(beeps.tick(avatars, 0.2f).empty());
        holder.apply_pose(Vec3{}, 0.0f, 0.0f, DmProtocol::flag_scanner);
        const std::vector<const DmAvatar*> restarted =
            beeps.tick(avatars, 0.0f);
        CHECK_EQ(std::size_t{1}, restarted.size());
        CHECK(restarted[0] == &holder);
    }

    // ---- DmHudLayout --------------------------------------------------------
    {
        // A font with no glyphs draws every character as a 4 pixel space, 5
        // tall: enough to check the grid.
        retroeng::render::BitmapFont font =
            retroeng::render::BitmapFont::build(5, 4, nullptr, 0);
        const DmHudLayout layout(font, font, 2, 1, 320, 200, 40);
        CHECK_EQ(2, layout.pixel);
        CHECK_EQ(2, layout.dos);
        CHECK_EQ(160, layout.view_bottom);
        CHECK_EQ(14, layout.line_pitch());
        CHECK_EQ(14, layout.board_pitch());

        const std::vector<std::string> plain =
            DmHudLayout::score_texts(7, 10, 2, 5, std::nullopt);
        CHECK_EQ(std::size_t{2}, plain.size());
        CHECK_EQ(std::string("FRAGS 7/10"), plain[0]);
        CHECK_EQ(std::string("RANK 2/5"), plain[1]);
        const std::vector<std::string> timed =
            DmHudLayout::score_texts(7, 0, 1, 3, 65.0);
        CHECK_EQ(std::size_t{3}, timed.size());
        CHECK_EQ(std::string("FRAGS 7"), timed[0]);
        CHECK_EQ(std::string("RANK 1/3"), timed[1]);
        CHECK_EQ(std::string("1:05"), timed[2]);
        CHECK_EQ(std::string("0:00"),
                 DmHudLayout::score_texts(0, 0, 0, 0, -1.0)[2]);

        // A score line sits on a status line's row, from the right edge.
        CHECK(near(312.0, layout.score_line(0).x, 1e-4));
        CHECK(near(6.0, layout.score_line(0).y, 1e-4));
        CHECK(near(34.0, layout.score_line(2).y, 1e-4));

        // Status lines start at DOS x 4, row 3, and are sized by the font.
        const RectF status = layout.status_rect(0, "AB");
        CHECK(near(8.0, status.x, 1e-4));
        CHECK(near(6.0, status.y, 1e-4));
        CHECK(near(18.0, status.width, 1e-4));
        CHECK(near(12.0, status.height, 1e-4));

        // The chat ends just above the panel: the typed line first, the log
        // above it, newest lowest.
        const Vec2 typed = layout.chat_typed();
        CHECK(near(12.0, typed.x, 1e-4));
        CHECK(near(142.0, typed.y, 1e-4));
        CHECK(near(96.0, layout.chat_line(0, 3).y, 1e-4));
        CHECK(near(124.0, layout.chat_line(2, 3).y, 1e-4));
        const RectF box = layout.chat_box("SAY: hi_");
        CHECK(near(8.0, box.x, 1e-4));
        CHECK(near(138.0, box.y, 1e-4));
        CHECK(near(308.0, box.width, 1e-4));  // as wide as the room left
        CHECK(near(18.0, box.height, 1e-4));

        // The board: two title rows, the column titles and the players,
        // centred above the panel, columns as wide as their widest cell.
        const BoardLayout board = layout.board(
            {"SKYNET", "MAP.605 ARENA   BALANCED CLASSES"},
            {"BOB", "ALEX"}, 2);
        CHECK(near(8.0, board.box.x, 1e-4));
        CHECK(near(39.0, board.box.y, 1e-4));
        CHECK(near(304.0, board.box.width, 1e-4));
        CHECK(near(82.0, board.box.height, 1e-4));
        CHECK(near(16.0, board.columns[0], 1e-4));
        CHECK(near(84.0, board.columns[1], 1e-4));
        CHECK(near(144.0, board.columns[2], 1e-4));
        CHECK(near(212.0, board.columns[3], 1e-4));
        CHECK(near(280.0, board.columns[4], 1e-4));
        CHECK(near(47.0, board.top, 1e-4));

        // The round's end: the reason above the board, the key and ESC under
        // it.
        const int big_pixel =
            skynet::hud::DosHud::pixel_scale(320, 200);
        const RoundEndLayout end = layout.round_end(board.box, "TIME", true);
        CHECK(near(160.0, end.reason.x, 1e-4));
        CHECK(near(std::max(0.0f, 39.0f - 9.0f * big_pixel), end.reason.y,
                   1e-4));
        CHECK_EQ(std::string("ENTER  NEW ROUND"), end.key);
        CHECK(near(129.0, end.key_at.y, 1e-4));
        CHECK(near(143.0, end.menu_at.y, 1e-4));
        CHECK_EQ(std::string("WAITING FOR THE HOST"),
                 layout.round_end(board.box, "TIME", false).key);
        CHECK_EQ(std::string("ESC  MENU"), DmHudLayout::menu_key);

        // The centre line: DOS row 40, at the middle.
        CHECK(near(160.0, layout.centre_line().x, 1e-4));
        CHECK(near(40.0 * big_pixel, layout.centre_line().y, 1e-4));
    }

    // ---- BanList ------------------------------------------------------------
    {
        const TempFile file(std::vector<std::uint8_t>{'{', '"', 'b', 'a', 'n',
                                                     's', '"', ':', '[', ']', '}'});
        BanList list = BanList::load(file.path());
        CHECK_EQ(std::size_t{0}, list.entries().size());
        CHECK(list.path().has_value());

        const IpAddress address{10, 1, 2, 3};
        CHECK(!list.is_banned(address));
        const BanEntry entry = list.add(address, "Bob", "cheating");
        CHECK_EQ(std::string("10.1.2.3"), entry.address);
        CHECK_EQ(std::string("Bob"), entry.name);
        CHECK_EQ(std::string("cheating"), entry.reason);
        CHECK_EQ(std::size_t{20}, entry.when.size());
        CHECK_EQ('Z', entry.when.back());
        CHECK_EQ(std::size_t{1}, list.entries().size());
        CHECK(list.is_banned(address));

        // A second ban of the same address changes nothing.
        const BanEntry again = list.add(address, "Bob", "again");
        CHECK_EQ(entry.when, again.when);
        CHECK_EQ(std::size_t{1}, list.entries().size());

        const BanList reloaded = BanList::load(file.path());
        CHECK_EQ(std::size_t{1}, reloaded.entries().size());
        CHECK(reloaded.is_banned(address));
        CHECK_EQ(std::string("Bob"), reloaded.entries()[0].name);

        BanList remove = BanList::load(file.path());
        CHECK(remove.remove(address));
        CHECK_EQ(std::size_t{0}, remove.entries().size());
        CHECK(!remove.remove(address));
        CHECK_EQ(std::size_t{0}, BanList::load(file.path()).entries().size());
    }
    {
        const TempFile file(std::vector<std::uint8_t>{
            '{', '"', 'b', 'a', 'n', 's', '"', ':', '[', '{', '"', 'a', 'd',
            'd', 'r', 'e', 's', 's', '"', ':', '"', 'n', 'o', 'p', 'e', '"',
            '}', ']', '}'});
        CHECK_THROWS(BanList::load(file.path()));
    }
    {
        // No file: an empty list that keeps nothing.
        const BanList list;
        CHECK(!list.path().has_value());
        CHECK_EQ(std::size_t{0}, list.entries().size());
    }

    // ---- DmServer: a kill scores frags, points and a death ---------------
    {
        DmServer s = make_server();
        int died_victim = 0, died_killer = 0, died_weapon = 0, died_count = 0;
        s.died = [&](int victim, int killer, int weapon) {
            died_victim = victim;
            died_killer = killer;
            died_weapon = weapon;
            ++died_count;
        };
        CHECK(s.hit(2, 90.0f, 1, 3));
        CHECK(s.is_alive(2));
        CHECK(s.hit(2, 90.0f, 1, 3));
        CHECK(!s.is_alive(2));
        CHECK_EQ(1, died_count);
        CHECK_EQ(2, died_victim);
        CHECK_EQ(1, died_killer);
        CHECK_EQ(3, died_weapon);
        CHECK_EQ(1, s.players().at(1).frags);
        CHECK_EQ(0, s.players().at(1).deaths);
        CHECK_EQ(0, s.players().at(2).frags);
        CHECK_EQ(1, s.players().at(2).deaths);
        // DOS scoring (FUN_00121313): the first hit 100, the killing blow a
        // kill's 500 and no hit; the victim loses 400.
        CHECK_EQ(600, s.players().at(1).points);
        CHECK_EQ(-400, s.players().at(2).points);
        CHECK(!s.hit(2, 100.0f, 1, 3));  // the dead take no more
    }

    // ---- suicide and world deaths; bot kills count ----------------------
    {
        DmServer s = make_server();
        s.hit(1, 5000.0f, 1, 0);
        // DOS FUN_00122b52: killer 0, so no kill for anybody, one death and
        // scoring_death lost.
        CHECK_EQ(0, s.players().at(1).frags);
        CHECK_EQ(1, s.players().at(1).deaths);
        CHECK_EQ(-400, s.players().at(1).points);
        s.hit(2, 5000.0f, 0, 0);
        CHECK_EQ(0, s.players().at(2).frags);
        CHECK_EQ(1, s.players().at(2).deaths);
        CHECK_EQ(-400, s.players().at(2).points);
        DmPlayer* bot = s.add_bot(DmClass::Human);
        CHECK(bot->id < 0);
        CHECK(s.players().at(bot->id).alive);
        const int bot_id = bot->id;
        s.update(DmProtocol::respawn_delay);
        s.hit(1, 5000.0f, bot_id, 2);
        CHECK_EQ(1, s.players().at(bot_id).frags);  // a killer, not the world
        CHECK_EQ(0, s.players().at(1).frags);
    }

    // ---- respawn three seconds after death at full health ---------------
    {
        DmServer s = make_server();
        std::vector<int> respawns;
        s.respawned = [&](int id, const DmSpawn&) {
            respawns.push_back(id);
        };
        s.hit(2, 5000.0f, 1, 1);
        s.update(DmProtocol::respawn_delay - 0.1);
        CHECK(!s.is_alive(2));
        CHECK_EQ(std::size_t{0}, respawns.size());
        s.update(0.2);
        CHECK(s.is_alive(2));
        CHECK_EQ(std::size_t{1}, respawns.size());
        CHECK_EQ(2, respawns[0]);
        CHECK_EQ(DmProtocol::dos_health, s.players().at(2).health);
        CHECK_EQ(0.0f, s.players().at(2).armour);
    }

    // ---- DOS armour ------------------------------------------------------
    {
        DmServer s = make_server();
        DmPlayer& player = s.players().at(2);
        player.armour = 0.5f;
        s.hit(2, 100.0f, 1, 1);
        const float armour =
            0.5f - skynet::campaign::Soldier::armour_wear * 100.0f;
        CHECK(near(armour, player.armour, 1e-5));
        CHECK(near(DmProtocol::dos_health - (1.0f - armour) * 100.0f,
                   player.health, 1e-3));
    }

    // ---- a bar is DOS's 150 for every class under both rules ------------
    {
        CHECK(near(0x9600 / 256.0, DmProtocol::dos_health));
        for (const DmClassRules rules :
             {DmClassRules::Dos, DmClassRules::Balanced}) {
            DmSettings settings;
            settings.classes = rules;
            DmServer s = make_server(settings, 0);
            s.add_human(1, "H", DmClass::Human);
            s.add_human(2, "T", DmClass::Terminator);
            DmPlayer* bot = s.add_bot(DmClass::Terminator);
            s.level_ready(1);
            s.level_ready(2);
            for (const auto& entry : s.players()) {
                CHECK_EQ(DmProtocol::dos_health, entry.second.health);
            }
            CHECK_EQ(DmProtocol::dos_health, s.max_health_of(2));
            CHECK_EQ(DmProtocol::dos_health, s.max_health_of(bot->id));
        }
    }

    // ---- classes: DOS runs everyone at the soldier's pace ---------------
    {
        CHECK_EQ(1.0f, DmProtocol::speed_factor(DmClass::Human,
                                                DmClassRules::Dos));
        CHECK_EQ(1.0f, DmProtocol::speed_factor(DmClass::Terminator,
                                                DmClassRules::Dos));
        CHECK_EQ(1.0f, DmProtocol::speed_factor(DmClass::Human,
                                                DmClassRules::Balanced));
        CHECK_EQ(0.9f, DmProtocol::speed_factor(DmClass::Terminator,
                                                DmClassRules::Balanced));
        CHECK(DmSettings{}.classes == DmClassRules::Balanced);

        const double run = std::sqrt(400.0 * 400.0 + 310.0 * 310.0);
        const std::pair<DmClassRules, float> paces[] = {
            {DmClassRules::Dos, 1.0f}, {DmClassRules::Balanced, 0.9f}};
        for (const auto& pace : paces) {
            DmSettings settings;
            settings.classes = pace.first;
            DmServer s(settings, 1);
            s.add_human(1, "H", DmClass::Human);
            s.add_human(2, "T", DmClass::Terminator);
            CHECK(near(run, s.top_speed(1), 0.1));
            CHECK(near(run * pace.second, s.top_speed(2), 0.1));
            CHECK(near(pace.second, s.speed_of(2)));
        }
    }

    // ---- spawn is the one farthest from the living ----------------------
    {
        DmServer s = make_server(DmSettings{}, 0);
        s.add_human(1, "A", DmClass::Human);
        s.level_ready(1);
        s.players().at(1).position = Vec3{0.0f, 0.0f, 0.0f};
        s.add_human(2, "B", DmClass::Human);
        s.level_ready(2);
        CHECK((s.players().at(2).position != Vec3{0.0f, 0.0f, 0.0f}));
    }

    // ---- items follow the NETLEVEL counts and come back after 20 s ------
    {
        DmSettings settings;
        settings.items = {{"health", 2}, {"lasers", 1}, {"jeeps", 3}};
        settings.replenish = true;
        DmServer s = make_server(settings);
        CHECK_EQ(std::size_t{3}, s.pickups().size());
        // 0x11c407: the lasers come before the health, each on the next spot.
        std::vector<int> sprites;
        std::vector<Vec3> positions;
        for (const auto& entry : s.pickups()) {
            sprites.push_back(entry.second.sprite);
            positions.push_back(entry.second.position);
        }
        CHECK_EQ((std::vector<int>{25611, 27402, 27401}), sprites);
        CHECK((near_vec(Vec3{100.0f, 0.0f, 100.0f}, positions[0])));
        CHECK((near_vec(Vec3{200.0f, 0.0f, 200.0f}, positions[1])));
        CHECK((near_vec(Vec3{300.0f, 0.0f, 300.0f}, positions[2])));
        CHECK(near(20.0, DmProtocol::pickup_respawn));

        int health_key = 0;
        for (const auto& entry : s.pickups()) {
            if (entry.second.sprite != 25611) {
                health_key = entry.first;
                break;
            }
        }
        s.players().at(2).health = 100.0f;
        std::vector<int> spawned;
        s.pickup_spawned = [&](int key) { spawned.push_back(key); };
        CHECK(s.pickup(health_key, 2));
        CHECK(s.players().at(2).health > 100.0f);
        CHECK(!s.pickup(health_key, 1));  // taken
        s.update(DmProtocol::pickup_respawn - 0.1);
        CHECK(s.pickups().at(health_key).taken);
        s.update(0.2);
        CHECK(!s.pickups().at(health_key).taken);
        CHECK_EQ((std::vector<int>{health_key}), spawned);
    }

    // ---- without replenish, items and drops stay taken ------------------
    {
        DmSettings settings;
        settings.items = {{"armor", 1}};
        settings.replenish = false;
        DmServer s = make_server(settings);
        const int key = s.pickups().begin()->first;
        CHECK(s.pickup(key, 1));
        CHECK(s.players().at(1).armour > 0.0f);
        DmPickup* drop = s.drop(27401, Vec3{1.0f, 2.0f, 3.0f});
        CHECK(drop != nullptr);
        CHECK(drop->drop);
        CHECK(s.drop(12345, Vec3{}) == nullptr);  // no such item
        const int drop_key = drop->key;
        CHECK(s.pickup(drop_key, 2));
        s.update(1000.0);
        CHECK(s.pickups().at(key).taken);
        CHECK(s.pickups().at(drop_key).taken);
    }

    // ---- client pickups need the taker near -----------------------------
    {
        DmSettings settings;
        settings.items = {{"bullets", 1}};
        DmServer s = make_server(settings);
        const int item_key = s.pickups().begin()->first;
        const Vec3 at = s.pickups().begin()->second.position;
        s.players().at(2).position =
            at + Vec3{DmProtocol::pickup_reach + 1.0f, 0.0f, 0.0f};
        CHECK(!s.client_pickup(2, item_key));
        s.players().at(2).position = at;
        CHECK(s.client_pickup(2, item_key));
    }

    // ---- a time limit ends the round ------------------------------------
    {
        DmSettings settings;
        settings.time_limit_minutes = 1;
        DmServer s = make_server(settings);
        std::optional<std::string> over;
        std::vector<int> secs;
        s.match_over = [&](const std::string& reason) { over = reason; };
        s.time_changed = [&](int second) { secs.push_back(second); };
        s.update(59.5);
        CHECK(!over.has_value());
        s.update(1.0);
        CHECK(over.has_value());
        CHECK_EQ(std::string("TIME LIMIT REACHED"), *over);
        CHECK(!s.match_running());
        CHECK(!secs.empty());
        CHECK_EQ(0, secs.back());
        CHECK(!s.hit(1, 10.0f, 2, 1));  // no damage after the round
    }

    // ---- a frag limit ends the round, and restart wipes it --------------
    {
        DmSettings settings;
        settings.goal = DmGoal::Kills;
        settings.goal_limit = 2;
        settings.items = {{"health", 1}};
        DmServer s = make_server(settings);
        std::optional<std::string> over;
        s.match_over = [&](const std::string& reason) { over = reason; };
        s.hit(2, 5000.0f, 1, 1);
        s.update(DmProtocol::respawn_delay);
        s.pickup(s.pickups().begin()->first, 1);
        s.drop(27401, Vec3{1.0f, 1.0f, 1.0f});
        s.hit(2, 5000.0f, 1, 1);
        CHECK(over.has_value());
        CHECK_EQ(std::string("P1 REACHED 2 KILLS"), *over);

        s.restart();
        CHECK(s.match_running());
        for (const auto& entry : s.players()) {
            CHECK_EQ(0, entry.second.frags);
            CHECK_EQ(0, entry.second.deaths);
            CHECK_EQ(0, entry.second.points);
            CHECK(entry.second.alive);
        }
        CHECK_EQ(std::size_t{1}, s.pickups().size());  // the drop is gone
        CHECK(!s.pickups().begin()->second.taken);     // the item is back
    }

    // ---- reported hits are checked --------------------------------------
    {
        DmServer s = make_server();
        s.players().at(1).position = Vec3{};
        s.players().at(2).position =
            Vec3{DmProtocol::max_hit_range + 10.0f, 0.0f, 0.0f};
        CHECK(!s.client_hit(1, 2, 100.0f, 1));  // out of range
        s.players().at(2).position = Vec3{100.0f, 0.0f, 0.0f};
        CHECK(!s.client_hit(1, 2,
                            std::numeric_limits<float>::quiet_NaN(), 1));
        CHECK(!s.client_hit(1, 2, -50.0f, 1));  // no healing
        CHECK(!s.client_hit(1, 99, 50.0f, 1));  // nobody
        CHECK(!s.client_hit(7, 2, 50.0f, 1));   // not admitted
        CHECK(s.client_hit(1, 2, 1e9f, 1));     // capped ...
        CHECK_EQ(0.0f, s.players().at(2).health);
        CHECK(!s.is_alive(2));
    }

    // ---- a dead shooter lands shots only for a moment -------------------
    {
        DmServer s = make_server();
        s.players().at(1).position = Vec3{};
        s.players().at(2).position = Vec3{};
        s.hit(1, 5000.0f, 2, 1);
        s.update(1.0);
        CHECK(s.client_hit(1, 2, 10.0f, 6));  // a rocket still in the air
        s.update(1.0);
        CHECK(!s.client_hit(1, 2, 10.0f, 6));
    }

    // ---- inputs are rate limited ----------------------------------------
    {
        DmServer s = make_server();
        const Vec3 at = s.players().at(1).position;
        int ok = 0;
        for (int i = 0; i < 100; ++i) {
            ok += s.client_pose(1, at, 0.0f, 0.0f, 0) ? 1 : 0;
        }
        CHECK_EQ(15, ok);  // the pose burst
        s.update(1.0);
        CHECK(s.client_pose(1, at, 0.0f, 0.0f, 0));
        CHECK(!s.client_pose(1, Vec3{1e9f, 0.0f, 0.0f}, 0.0f, 0.0f, 0));
        const std::optional<std::string> chat =
            s.client_chat(1, "  hi\x07 ");
        CHECK(chat.has_value());
        CHECK_EQ(std::string("hi"), *chat);
    }

    // ---- names are cleaned and unique, and the server fills up ----------
    {
        DmSettings settings;
        settings.max_players = 2;
        DmServer s(settings, 1);
        CHECK_EQ(std::string("BOB"),
                 s.add_human(1, "BOB", DmClass::Human)->name);
        CHECK_EQ(std::string("bob2"),
                 s.add_human(2, " bob\xE2\x80\xAE", DmClass::Human)->name);
        CHECK(s.add_human(3, "X", DmClass::Human) == nullptr);  // full
        CHECK(s.add_human(2, "Y", DmClass::Human) == nullptr);  // id taken
        DmServer other(DmSettings{}, 1);
        CHECK_EQ(std::string("PLAYER"),
                 other.add_human(1, "\x01", DmClass::Human)->name);
    }

    // ---- a class change is worn from the next spawn ---------------------
    {
        DmServer s = make_server();
        CHECK(s.client_set_class(2, DmClass::Terminator));
        CHECK(s.players().at(2).cls == DmClass::Human);
        s.hit(2, 5000.0f, 1, 1);
        s.update(DmProtocol::respawn_delay);
        CHECK(s.players().at(2).cls == DmClass::Terminator);
        CHECK_EQ(DmProtocol::dos_health, s.players().at(2).health);
        CHECK_EQ(DmProtocol::balanced_machine_speed, s.speed_of(2));
    }

    // ---- only a human on foot carries the scanner -----------------------
    {
        DmServer s = make_server();
        CHECK_EQ(DmProtocol::flag_scanner,
                 s.server_flags(1, DmProtocol::flag_scanner));
        s.client_set_class(2, DmClass::Terminator);
        s.hit(2, 5000.0f, 1, 1);
        s.update(DmProtocol::respawn_delay);
        CHECK_EQ(0, s.server_flags(2, DmProtocol::flag_scanner));
    }

    // ---- the scoreboard's kills order -----------------------------------
    {
        DmServer s = make_server(DmSettings{}, 3);
        s.hit(3, 5000.0f, 2, 1);
        s.hit(1, 5000.0f, 1, 1);  // suicide: a death, no kill taken away
        const std::vector<const DmPlayer*> board = s.scoreboard();
        CHECK_EQ(std::size_t{3}, board.size());
        CHECK_EQ(2, board[0]->id);
        CHECK_EQ(1, board[1]->id);
        CHECK_EQ(3, board[2]->id);
    }

    // ---- a client's shot from afar or with a gun it lacks is refused -----
    {
        // Security review (phase 3): a client's shot must leave from near
        // where the server has it (the bots hear shots there), with a weapon
        // it can fire (the bots weigh enemies' weapons).
        DmServer s(DmSettings{}, 1);
        DmPlayer* p = s.add_human(2, "P2", DmClass::Human);
        p->alive = true;
        p->position = Vec3{500.0f, 0.0f, 500.0f};
        const Vec3 ahead = -Vec3::unit_z();
        CHECK(s.client_fire(2, 7, Vec3{500.0f, 75.0f, 460.0f}, ahead));
        // A decoy far off; no such weapon; the jeep's gun, on foot.
        CHECK(!s.client_fire(2, 7, Vec3{5000.0f, 75.0f, 5000.0f}, ahead));
        CHECK(!s.client_fire(2, 99, Vec3{500.0f, 75.0f, 460.0f}, ahead));
        CHECK(!s.client_fire(2, 24, Vec3{500.0f, 75.0f, 460.0f}, ahead));
        CHECK_EQ(7, s.players().at(2).weapon);
    }

    // ---- bots: the nearest player in sight is the target ----------------
    {
        // Player 2 is nearer but behind the wall; player 3 stands in the open,
        // 45 deg to the right (in the view cone since phase 3: a new face is
        // seen ahead, not all round).
        std::vector<Triangle> tris = bot_floor();
        add_bot_wall(tris);
        BotSetup s(std::move(tris), 1,
                   {Vec3{0.0f, 0.0f, -900.0f}, Vec3{1500.0f, 0.0f, -1500.0f}});
        s.bot->think(s.server, s.out);
        CHECK(s.bot->senses().target().has_value());
        CHECK_EQ(3, *s.bot->senses().target());
        CHECK(s.bot->senses().target_visible());
    }
    {
        // Without the wall the nearer one is the target.
        BotSetup s(bot_floor(), 1,
                   {Vec3{0.0f, 0.0f, -900.0f}, Vec3{1500.0f, 0.0f, -1500.0f}});
        s.bot->think(s.server, s.out);
        CHECK(s.bot->senses().target().has_value());
        CHECK_EQ(2, *s.bot->senses().target());
    }
    {
        // Somebody behind it, not near, is not seen.
        BotSetup s(bot_floor(), 1, {Vec3{0.0f, 0.0f, 1500.0f}});
        s.bot->think(s.server, s.out);
        CHECK(!s.bot->senses().target().has_value());
    }
    {
        // Nobody beyond the see range, nobody dead.
        BotSetup s(bot_floor(), 1,
                   {Vec3{0.0f, 0.0f, -(BotSenses::see_range + 100.0f)},
                    Vec3{300.0f, 0.0f, 0.0f}});
        s.server.players().at(3).alive = false;
        s.bot->think(s.server, s.out);
        CHECK(!s.bot->senses().target().has_value());
    }

    // ---- bots on the arena's nav mesh walk round the wall --------------
    {
        std::vector<Triangle> tris = bot_floor();
        add_bot_wall(tris);
        BotTestWorld world(std::move(tris));
        const std::shared_ptr<skynet::navigation::NavMesh> mesh =
            skynet::navigation::NavMesh::build(
                world.world, skynet::navigation::nav_agents::soldier(),
                skynet::navigation::nav_agents::soldier_cells());
        CHECK(mesh != nullptr);
        if (mesh) {
            DmServer server(DmSettings{}, 1);
            DmPlayer* human = server.add_human(2, "H", DmClass::Human);
            human->alive = true;
            human->position = Vec3{0.0f, 0.0f, -900.0f};
            DmPlayer* me = server.add_bot(DmClass::Human);
            me->alive = true;

            std::mt19937 rng{7};
            BotRecorder out;
            out.server = &server;
            BotBrain bot(me->id, 1, world.world, shipped_weapons(), rng, mesh);
            bot.spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);

            // Chasing the place the human was last seen: the mesh finds the way
            // round the wall, so the path has corners and leads off the straight
            // line into it.
            bot.senses().chase(2, Vec3{0.0f, 0.0f, -900.0f});
            bot.step(bot_dt, server, out);
            const std::vector<Vec3> path = bot.path();
            CHECK(!path.empty());
            if (!path.empty()) {
                CHECK((std::fabs(path.front().x) > 200.0f ||
                       path.front().z > -500.0f));
            }
            CHECK(bot.legs().want().z > -0.9f);  // not straight at the wall

            // The same bot without a mesh: straight at the goal, no path.
            std::mt19937 other_rng{7};
            BotBrain plain(me->id, 1, world.world, shipped_weapons(), other_rng);
            plain.spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);
            plain.senses().chase(2, Vec3{0.0f, 0.0f, -900.0f});
            plain.step(bot_dt, server, out);
            CHECK(plain.path().empty());
            CHECK(plain.legs().want().z < -0.9f);
        }
    }

    // ---- a bot boards a parked jeep and drives it (BotRide) ------------
    {
        DmSettings settings;
        settings.items["jeeps"] = 1;
        settings.items["hks"] = 0;
        BotSetup s(bot_floor(), 2, {}, settings);
        DmServer& server = s.server;
        server.place_vehicles({Vec3{220.0f, 0.0f, 0.0f}}, {});
        CHECK_EQ(std::size_t{1}, server.vehicles().size());
        const int bot_id = s.bot->id();
        const Vec3 start = s.bot->body().position;

        // A free vehicle is a goal worth its walk (phase 3): it walks there
        // and boards.
        bool boarded = false;
        for (int i = 0; i < 60 * 20 && !boarded; ++i) {
            s.out.now += bot_dt;
            s.server.update(bot_dt);
            s.bot->step(bot_dt, s.server, s.out);
            boarded = server.vehicle_of(bot_id) != nullptr;
        }

        CHECK(boarded);
        if (boarded) {
            CHECK(s.bot->driver().riding());
            CHECK(s.bot->driver().vehicle() == skynet::missions::VehicleMode::Jeep);
            CHECK_EQ(1, s.bot->driver().boarded());
            CHECK(s.bot->state() == BotState::Ride);
            // A few seconds later it has driven off the spawn and its heading
            // is the car's.
            for (int i = 0; i < 60 * 4; ++i) {
                s.out.now += bot_dt;
                s.server.update(bot_dt);
                s.bot->step(bot_dt, s.server, s.out);
            }
            const Vec3 moved = s.bot->body().position - start;
            CHECK(std::hypot(moved.x, moved.z) > 50.0f);
            // It has been in the seat for the four seconds since.
            CHECK(s.bot->driver().seconds() > 3.0f);

            // The hull gone, it climbs out (a jeep leaves at once).
            DmVehicle* car = server.vehicle_of(bot_id);
            CHECK(car != nullptr);
            if (car != nullptr) {
                car->hull = 0.0f;
            }
            bool out = false;
            for (int i = 0; i < 60 * 3 && !out; ++i) {
                s.out.now += bot_dt;
                s.server.update(bot_dt);
                s.bot->step(bot_dt, s.server, s.out);
                out = server.vehicle_of(bot_id) == nullptr;
            }
            CHECK(out);
            CHECK(!s.bot->driver().riding());
            CHECK(s.bot->state() == BotState::SeekItem);
        }
    }

    // ---- the same with an HK: it boards, flies, and lands to get out -----
    {
        DmSettings settings;
        settings.items["jeeps"] = 0;
        settings.items["hks"] = 1;
        BotSetup s(bot_floor(), 2, {}, settings);
        DmServer& server = s.server;
        server.place_vehicles({}, {Vec3{240.0f, 0.0f, 0.0f}});
        CHECK_EQ(std::size_t{1}, server.vehicles().size());
        const int bot_id = s.bot->id();

        bool boarded = false;
        for (int i = 0; i < 60 * 20 && !boarded; ++i) {
            s.out.now += bot_dt;
            s.server.update(bot_dt);
            s.bot->step(bot_dt, s.server, s.out);
            boarded = server.vehicle_of(bot_id) != nullptr;
        }

        CHECK(boarded);
        if (boarded) {
            CHECK(s.bot->driver().vehicle() == skynet::missions::VehicleMode::Hk);

            // It climbs to the cruise height over the floor on its way.
            float highest = 0.0f;
            for (int i = 0; i < 60 * 6; ++i) {
                s.out.now += bot_dt;
                s.server.update(bot_dt);
                s.bot->step(bot_dt, s.server, s.out);
                highest = std::max(highest, s.bot->body().position.y);
            }
            CHECK(highest > 150.0f);

            // The hull gone: it lands first, then climbs out.
            DmVehicle* hk = server.vehicle_of(bot_id);
            CHECK(hk != nullptr);
            if (hk != nullptr) {
                hk->hull = 0.0f;
            }
            bool out = false;
            for (int i = 0; i < 60 * 12 && !out; ++i) {
                s.out.now += bot_dt;
                s.server.update(bot_dt);
                s.bot->step(bot_dt, s.server, s.out);
                out = server.vehicle_of(bot_id) == nullptr;
            }
            CHECK(out);
            CHECK(!s.bot->driver().riding());
        }
    }

    // ---- a wall between them means no target and no shot ----------------
    {
        std::vector<Triangle> tris = bot_floor();
        add_bot_wall(tris);
        BotSetup s(std::move(tris), 2, {Vec3{0.0f, 0.0f, -900.0f}});
        run_bot(s, 3.0f);
        CHECK(!s.bot->senses().target().has_value());
        CHECK(s.out.shots.empty());
        CHECK(!s.bot->self().can_see(BotSelf::eye_of(Vec3{0.0f, 0.0f, 0.0f}),
                              BotSelf::eye_of(Vec3{0.0f, 0.0f, -900.0f})));
        CHECK(s.bot->self().can_see(BotSelf::eye_of(Vec3{0.0f, 0.0f, 0.0f}),
                             BotSelf::eye_of(Vec3{1000.0f, 0.0f, -900.0f})));
    }

    // ---- the ray stops at the target: a wall behind him does not hide him
    {
        std::vector<Triangle> tris = bot_floor();
        add_bot_wall(tris);
        BotSetup s(std::move(tris), 1, {});
        CHECK(s.bot->self().can_see(BotSelf::eye_of(Vec3{0.0f, 0.0f, 0.0f}),
                             BotSelf::eye_of(Vec3{0.0f, 0.0f, -300.0f})));
    }

    // ---- it keeps its weapon's distance while strafing ------------------
    {
        BotSetup s(bot_floor(), 1, {});
        s.bot->hold(1);  // UZI: 700
        const Vec3 ahead = -Vec3::unit_z();
        CHECK(dot(s.bot->legs().keep_distance(ahead * 2000.0f, bot_dt), ahead) >
              0.9f);
        CHECK(dot(s.bot->legs().keep_distance(ahead * 200.0f, bot_dt), ahead) <
              -0.9f);
        const Vec3 within = s.bot->legs().keep_distance(ahead * 700.0f, bot_dt);
        CHECK(near(0.0f, dot(within, ahead), 1e-3));
        CHECK(near(1.0f, within.length(), 1e-3));
        s.bot->hold(7);  // LASER RIFLE: 1400, so 700 is too near
        CHECK(dot(s.bot->legs().keep_distance(ahead * 700.0f, bot_dt), ahead) <
              0.0f);
    }

    // ---- it reacts, then fires bursts that hit for the table's points ---
    {
        BotSetup s(bot_floor(), 0, {Vec3{0.0f, 0.0f, -700.0f}});
        s.bot->hold(1);
        // 12 s, not C#'s 6: a skill-0 bot strafing at 700 lands one shot in
        // ~16 since phase 3's aim, and C++'s stream differs from C#'s.
        run_bot(s, 12.0f);
        CHECK(s.bot->senses().target().has_value());
        CHECK_EQ(2, *s.bot->senses().target());
        CHECK(!s.out.shots.empty());
        // Skill 0 waits its 0.9 s reaction (plus the first think and the turn).
        CHECK(s.out.shots[0].at >= BotSkill::levels[0].reaction);
        // Never faster than the UZI's DOS rate (5 a second).
        for (std::size_t i = 1; i < s.out.shots.size(); ++i) {
            CHECK(s.out.shots[i].at - s.out.shots[i - 1].at >=
                  1.0f / 5.0f - bot_dt * 1.5f);
        }

        // Bursts of 3-6 shots, then a pause: some gap is longer than the
        // cadence.
        bool paused = false;
        for (std::size_t i = 1; i < s.out.shots.size(); ++i) {
            paused = paused ||
                     s.out.shots[i].at - s.out.shots[i - 1].at > 0.5f;
        }
        CHECK(paused);
        // The hits are the UZI's 10 points, on player 2.
        CHECK(!s.out.hits.empty());
        for (const auto& hit : s.out.hits) {
            CHECK_EQ(2, hit.first);
            CHECK_EQ(10.0f, hit.second);
        }
        for (const auto& shot : s.out.shots) {
            CHECK_EQ(1, shot.weapon);
        }
    }

    // ---- a sharp bot lands more than a poor one -------------------------
    {
        const auto landed = [](int skill) {
            BotSetup s(bot_floor(), skill, {Vec3{0.0f, 0.0f, -1400.0f}});
            s.bot->hold(7);
            run_bot(s, 20.0f);
            const std::size_t tries =
                std::max<std::size_t>(s.out.shots.size(), 1);
            return s.out.hits.size() * 100 / tries;
        };
        CHECK(landed(2) > landed(0));
    }

    // ---- its bolt flies DOS's 6000, as the player's (#79) ---------------
    {
        BotSetup s(bot_floor(), 2, {Vec3{0.0f, 400.0f, -700.0f}});
        s.bot->hold(7);
        while (s.bot->shots().in_flight() == 0 && s.out.now < 12.0f) {
            run_bot(s, bot_dt);
        }

        // Nobody left to strike, and it flies up: 1800 a second for 2 s.
        s.server.players().at(2).alive = false;
        CHECK(s.bot->shots().in_flight() > 0);
        for (float t = 0.0f; t < 2.0f; t += bot_dt) {
            s.bot->step_shots(bot_dt, s.server, s.out);
        }

        CHECK(s.bot->shots().in_flight() > 0);
        for (float t = 0.0f; t < 2.0f; t += bot_dt) {
            s.bot->step_shots(bot_dt, s.server, s.out);
        }

        CHECK_EQ(0, s.bot->shots().in_flight());
    }

    // ---- a target out of sight is chased, then given up -----------------
    {
        std::vector<Triangle> tris = bot_floor();
        add_bot_wall(tris);
        BotSetup s(std::move(tris), 1, {Vec3{-1000.0f, 0.0f, -900.0f}});
        s.bot->think(s.server, s.out);
        CHECK_EQ(2, *s.bot->senses().target());
        // It steps behind the wall: chased to where it was seen, then
        // dropped.
        s.server.players().at(2).position = Vec3{0.0f, 0.0f, -1000.0f};
        s.bot->think(s.server, s.out);
        CHECK_EQ(2, *s.bot->senses().target());
        CHECK(!s.bot->senses().target_visible());
        CHECK((s.bot->senses().last_seen() == Vec3{-1000.0f, 0.0f, -900.0f}));
        const int thinks =
            static_cast<int>(BotSenses::lose_after / BotSenses::think_interval) +
            1;
        for (int i = 0; i < thinks; ++i) {
            s.bot->think(s.server, s.out);
        }

        CHECK(!s.bot->senses().target().has_value());
    }
    {
        // A dead target is dropped at once.
        BotSetup s(bot_floor(), 1, {Vec3{0.0f, 0.0f, -900.0f}});
        s.bot->think(s.server, s.out);
        CHECK_EQ(2, *s.bot->senses().target());
        s.server.players().at(2).alive = false;
        s.bot->think(s.server, s.out);
        CHECK(!s.bot->senses().target().has_value());
    }

    // ---- it roams to items, takes what it walks over and jumps a kerb ---
    {
        std::vector<Triangle> tris = bot_floor();
        add_quad(tris, Vec3{-400.0f, 0.0f, -300.0f},
                 Vec3{400.0f, 0.0f, -300.0f},
                 Vec3{400.0f, 40.0f, -300.0f},
                 Vec3{-400.0f, 40.0f, -300.0f});
        add_quad(tris, Vec3{-400.0f, 40.0f, -300.0f},
                 Vec3{400.0f, 40.0f, -300.0f},
                 Vec3{400.0f, 40.0f, -3000.0f},
                 Vec3{-400.0f, 40.0f, -3000.0f});
        BotSetup s(std::move(tris), 1, {});
        DmArena arena;
        arena.map = 605;
        arena.spawns = {DmSpawn{Vec3{0.0f, 1.0f, 0.0f}, 0.0f}};
        arena.item_spots = {Vec3{0.0f, 40.0f, -1200.0f}};
        s.server.set_arena(arena);
        CHECK(s.server.drop(25601, Vec3{0.0f, 40.0f, -1200.0f}) != nullptr);
        CHECK_EQ(std::size_t{1}, s.server.pickups().size());
        const int key = s.server.pickups().begin()->first;
        s.bot->pick_goal(s.server);
        CHECK(s.bot->goals().goal().has_value());
        CHECK((*s.bot->goals().goal() == Vec3{0.0f, 40.0f, -1200.0f}));
        bool jumped = false;
        for (float t = 0.0f; t < 8.0f && s.out.pickups.empty();
             t += bot_dt) {
            s.bot->step(bot_dt, s.server, s.out);
            jumped = jumped || s.bot->legs().jumped();
        }

        CHECK(jumped);
        CHECK(std::find(s.out.pickups.begin(), s.out.pickups.end(), key) !=
              s.out.pickups.end());
        CHECK(s.bot->body().position.y > 30.0f);
        CHECK(s.bot->legs().walked() > 1000.0f);
    }

    // ---- the dedicated server (the installed data) -----------------------
    dedicated_server_tests();

    // ---- the network front end ------------------------------------------
    headless_options_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
