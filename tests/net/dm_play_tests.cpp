// Port of the C# 1.2.0+ deathmatch tests (DmGameTests, DmAvatarTableTests,
// DmSessionTests, BotBrainTests, FrameAllocationTests): the grunts, the gun in
// the players' hands and its pose bits, and the avatar meshes built at load.

#include "support/test_support.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "retroeng/audio/mixer.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/net/net_address.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/game_data.h"
#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "audio/sound_event.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/session_commands.h"
#include "gameplay/enemies/enemy_models.h"
#include "render/actors/avatar_renderer.h"
#include "net/bot_brain.h"
#include "net/dm_avatar.h"
#include "ui/menu/avatar_preview.h"
#include "net/dm_avatar_table.h"
#include "net/dm_commands.h"
#include "net/dm_game.h"
#include "net/dm_host.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"
#include "net/dm_server.h"
#include "net/dm_state.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet_tests {

using namespace skynet::net;
using skynet::actors::AvatarRenderer;
using retroeng::Vec3;
using skynet::audio::PlayerSounds;
using skynet::audio::SoundEvent;
using skynet::audio::SoundEventKind;
using skynet::weapons::WeaponTable;

namespace {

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

// ---- the gun in hand -------------------------------------------------------

/// Bits 8-15 of the pose flags: the record in hand + 1 (DOS's player byte
/// +0x20); none outside 0..254.
void weapon_bits_round_trip() {
    CHECK_EQ(-1, DmProtocol::weapon_of(0));
    CHECK_EQ(0, DmProtocol::weapon_of(DmProtocol::weapon_bits(0)));
    CHECK_EQ(7, DmProtocol::weapon_of(DmProtocol::weapon_bits(7) |
                                      DmProtocol::flag_moving));
    CHECK_EQ(0, DmProtocol::weapon_bits(-1));
    CHECK_EQ(0, DmProtocol::weapon_bits(255));
    CHECK_EQ(0, DmProtocol::weapon_bits(4) &
                    (DmProtocol::flag_moving | DmProtocol::flag_firing |
                     DmProtocol::flag_dead | DmProtocol::vehicle_mask |
                     DmProtocol::flag_scanner));
    CHECK_EQ(9, DmProtocol::version);
}

/// +0x45: 0x31c37 (AVSOL*, terminators too) or 0x31adb (AVFEM*), one model
/// per record 0..11.
void each_avatar_holds_its_gun() {
    const auto gun = [](int number, int record) {
        const std::string* file = DmAvatarTable::gun(number, record);
        return file != nullptr ? *file : std::string("(none)");
    };
    CHECK_EQ(std::string("AVSOLUZI.3D"), gun(1, 1));
    CHECK_EQ(std::string("AVFEMLSC.3D"), gun(8, 11));
    for (int n = 4; n < 8; ++n) {
        CHECK_EQ(std::string("AVSOLTRK.3D"), gun(n, 0));
    }
    CHECK_EQ(std::string("AVFEMM16.3D"), gun(13, 2));

    // The owner's call: the super UZI (no entry in DOS) shows the UZI.
    CHECK_EQ(std::string("AVFEMUZI.3D"), gun(8, WeaponTable::super_uzi));
    CHECK(DmAvatarTable::gun(1, WeaponTable::super_uzi + 1) == nullptr);
    CHECK(DmAvatarTable::gun(1, -1) == nullptr);
}

/// The host screen frames the whole avatar: the head is a model of its own.
void the_head_counts_to_the_height() {
    using skynet::menu::AvatarPreview;
    skynet::enemies::EnemyModelInfo body{};
    body.bounds.min.y = 0.0f;
    body.bounds.max.y = 60.0f;
    skynet::enemies::EnemyModelInfo head{};
    head.bounds.min.y = 55.0f;
    head.bounds.max.y = 75.0f;
    CHECK(AvatarPreview::height_of(body, &head) == 75.0f);
    CHECK(AvatarPreview::height_of(body, nullptr) == 60.0f);
}

/// DOS's player byte +0x20: the weapon in a pose stays on the roster and
/// rides along in the flags the others get.
void weapon_travels_with_the_pose() {
    DmServer server(DmSettings{}, 1);
    DmPlayer* host = server.add_human(1, "HOST", DmClass::Human);
    DmPlayer* alice = server.add_human(2, "ALICE", DmClass::Human);
    host->alive = true;
    alice->alive = true;

    const int flags =
        server.pose(2, Vec3{}, 0.0f, 0.0f, DmProtocol::weapon_bits(4));
    CHECK_EQ(4, server.players().at(2).weapon);
    CHECK_EQ(4, DmProtocol::weapon_of(flags));
    CHECK_EQ(0, DmProtocol::weapon_of(
                    server.server_flags(1, DmProtocol::weapon_bits(0))));

    // A pose without the bits keeps the roster's weapon.
    server.pose(2, Vec3{}, 0.0f, 0.0f, 0);
    CHECK_EQ(4, server.players().at(2).weapon);
}

/// A recorder that relays the bot's poses to the server.
struct PoseRelay : BotOutput {
    DmServer* server = nullptr;

    void pose(int id, const Vec3& feet, float yaw, float pitch,
              int flags) override {
        server->pose(id, feet, yaw, pitch, flags);
    }
    void fire(int, int, const Vec3&, const Vec3&) override {}
    void hit(int, int, float, int) override {}
    void self_hit(int, float, int) override {}
    void pickup(int, int) override {}
};

/// A bot's poses carry the weapon in its hand.
void bot_poses_carry_the_weapon() {
    using retroeng::physics::Triangle;
    constexpr float half = 8000.0f;
    constexpr float bot_dt = 1.0f / 60.0f;
    constexpr int held = 7;

    retroeng::physics::TriangleGrid grid(std::vector<Triangle>{
        Triangle{{-half, 0.0f, -half}, {half, 0.0f, -half}, {half, 0.0f, half}, -1},
        Triangle{{-half, 0.0f, -half}, {half, 0.0f, half}, {-half, 0.0f, half}, -1}});
    retroeng::physics::CollisionWorld world;
    world.add(grid);
    const WeaponTable table = WeaponTable::shipped();
    std::mt19937 rng(7);

    DmServer server(DmSettings{}, 1);
    DmPlayer* player = server.add_bot(DmClass::Human);
    player->alive = true;
    BotBrain bot(player->id, 1, world, table, rng);
    bot.spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);
    bot.hold(held);
    PoseRelay out;
    out.server = &server;
    for (float t = 0.0f; t < 1.0f; t += bot_dt) {
        server.update(bot_dt);
        bot.step(bot_dt, server, out);
    }

    CHECK_EQ(held, server.players().at(bot.id()).weapon);
}

// ---- the avatar meshes at load ---------------------------------------------

/// Every avatar's body, its guns and the vehicles are built before play
/// (AvatarRenderer::wanted).
void every_avatar_mesh_known_before_play() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }

    skynet::enemies::EnemyModels models(data.get());
    std::set<std::tuple<std::string, int, int>> wanted;
    for (const AvatarRenderer::Wanted& w :
         AvatarRenderer::wanted(models, DmAvatarTable::all())) {
        wanted.emplace(w.model->file, w.frame, w.skin ? w.skin->second : -1);
    }

    for (const DmAvatarLook& look : DmAvatarTable::all()) {
        const auto* body = models.get(look.body);
        if (body == nullptr) {
            continue;
        }

        const int skin = look.skin_remap() ? look.skin_remap()->second : -1;
        CHECK(wanted.count({body->file, body->frames - 1, skin}) == 1);
        for (int record = 0; record < DmAvatarTable::gun_count; ++record) {
            const auto* gun = models.get(*DmAvatarTable::gun(look.number, record));
            if (gun != nullptr) {
                CHECK(wanted.count({gun->file, gun->frames - 1, -1}) == 1);
            }
        }
    }

    const auto* jeep = models.get(DmVehicleModels::parked_jeep);
    CHECK(jeep != nullptr);
    if (jeep != nullptr) {
        CHECK(wanted.count({jeep->file, 0, -1}) == 1);
    }
}

// ---- the grunts ------------------------------------------------------------

bool heard(const std::vector<SoundEvent>& trace, SoundEventKind kind, int id) {
    return std::any_of(trace.begin(), trace.end(), [&](const SoundEvent& e) {
        return e.kind == kind && e.id == id;
    });
}

/// DOS's FUN_00122b52 in a net game too: a hit he lives through grunts, a
/// death plays grunt9 (108); another's death is heard where the body falls.
void hurts_grunt_and_deaths_scream() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }

    constexpr std::size_t silence = 44100;
    retroeng::audio::Mixer mixer;
    skynet::audio::SoundBank sounds(
        mixer, [](std::string_view) {
            return std::optional<std::vector<std::uint8_t>>(
                std::vector<std::uint8_t>(silence));
        });
    std::vector<SoundEvent> trace;
    sounds.trace = [&trace](const SoundEvent& e) { trace.push_back(e); };
    skynet::campaign::GameSession session(*data, &sounds);

    DmRunOptions options;
    options.host_map = 605;
    options.port = 0;
    retroeng::net::IpAddress loopback;
    CHECK(retroeng::net::IpAddress::try_parse("127.0.0.1", loopback));
    options.bind = loopback;
    options.discovery = false;
    options.name = "HOST";
    options.bots = 1;
    std::string error;
    std::unique_ptr<DmGame> game = DmGame::start_host(session, options, &error);
    CHECK(game != nullptr);
    if (!game) {
        return;
    }

    // Until the bot stands in the arena.
    constexpr float frame_dt = 1.0f / 60.0f;
    const auto budget = std::chrono::seconds(20);
    const auto started = std::chrono::steady_clock::now();
    const auto bot_alive = [&game]() -> const DmAvatar* {
        for (const auto& [id, a] : game->avatars()) {
            (void)id;
            if (a.alive()) {
                return &a;
            }
        }
        return nullptr;
    };
    while (bot_alive() == nullptr &&
           std::chrono::steady_clock::now() - started < budget) {
        game->frame(frame_dt);
    }
    const DmAvatar* bot = bot_alive();
    CHECK(bot != nullptr);
    if (bot == nullptr) {
        return;
    }

    // The bot dies: grunt9 at its body.
    constexpr int weapon = 1;
    const int bot_id = bot->id;
    game->host()->hit(bot_id, 10000.0f, weapon);
    CHECK(heard(trace, SoundEventKind::Play3D, PlayerSounds::death_grunt));

    // The host is hurt, then killed: a pain grunt, then grunt9 without a place.
    trace.clear();
    game->host()->hit(game->local_id(), 10.0f, weapon, bot_id);
    const auto& pains = PlayerSounds::pain_grunts();
    CHECK(std::any_of(trace.begin(), trace.end(), [&pains](const SoundEvent& e) {
        return e.kind == SoundEventKind::Play2D &&
               std::find(pains.begin(), pains.end(), e.id) != pains.end();
    }));
    game->host()->hit(game->local_id(), 10000.0f, weapon, bot_id);
    CHECK(heard(trace, SoundEventKind::Play2D, PlayerSounds::death_grunt));
}


/// A frame caught with `navmesh on` keeps the bots' mesh outline after the
/// game goes: the frame build may still draw it (the outline is shared, not
/// pointed into the game).
void caught_nav_outline_outlives_the_game() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }
    skynet::campaign::GameSession session(*data, nullptr);

    DmRunOptions options;
    options.host_map = 605;
    options.port = 0;
    retroeng::net::IpAddress loopback;
    CHECK(retroeng::net::IpAddress::try_parse("127.0.0.1", loopback));
    options.bind = loopback;
    options.discovery = false;
    options.name = "HOST";
    options.bots = 1;
    std::string error;
    std::unique_ptr<DmGame> game = DmGame::start_host(session, options, &error);
    CHECK(game != nullptr);
    if (!game) {
        return;
    }
    retroeng::commands::CommandRegistry commands;
    game->register_commands(commands);
    commands.run("navmesh on");

    // Until the bots' mesh shows.
    constexpr float frame_dt = 1.0f / 60.0f;
    const auto budget = std::chrono::seconds(20);
    const auto started = std::chrono::steady_clock::now();
    DmFrame frame;
    game->capture(frame);
    while (frame.nav_outline == nullptr &&
           std::chrono::steady_clock::now() - started < budget) {
        game->frame(frame_dt);
        game->capture(frame);
    }
    CHECK(frame.nav_outline != nullptr);
    if (frame.nav_outline == nullptr) {
        return;
    }
    const std::size_t lines = frame.nav_outline->size();
    CHECK(lines > 0);

    // The game goes; the frame's outline stays whole (ASan).
    game->dispose();
    game.reset();
    CHECK(frame.nav_outline->size() == lines);
}

/// In a network game without the host's cheats, hurt and enemies (and its
/// other names) refuse as the other cheats do; the session is never asked.
void dm_refuses_hurt_and_enemies() {
    retroeng::commands::CommandRegistry registry;
    skynet::campaign::SessionCommands::register_commands(
        registry, []() -> skynet::campaign::GameSession& {
            throw std::runtime_error("the session was asked");
        });
    DmCommands::guard(
        registry, [] { return true; }, [] { return false; });

    for (const char* line : {"hurt 100", "enemies", "showspawns", "cfyr"}) {
        INFO(line);
        const std::vector<std::string> out = registry.run(line);
        REQUIRE(out.size() == 1);
        CHECK(out[0].find("has not allowed cheats") != std::string::npos);
    }
}

}  // namespace

TEST_SUITE("dm_play") {

TEST_CASE("dm_play: dm refuses hurt and enemies") {
    dm_refuses_hurt_and_enemies();
}

TEST_CASE("dm_play: weapon bits round trip") {
    weapon_bits_round_trip();
}

TEST_CASE("dm_play: each avatar holds its gun") {
    each_avatar_holds_its_gun();
}

TEST_CASE("dm_play: the head counts to the height") {
    the_head_counts_to_the_height();
}

TEST_CASE("dm_play: weapon travels with the pose") {
    weapon_travels_with_the_pose();
}

TEST_CASE("dm_play: bot poses carry the weapon") {
    bot_poses_carry_the_weapon();
}

TEST_CASE("dm_play: every avatar mesh known before play") {
    every_avatar_mesh_known_before_play();
}

TEST_CASE("dm_play: hurts grunt and deaths scream") {
    hurts_grunt_and_deaths_scream();
}

TEST_CASE("dm_play: caught nav outline outlives the game") {
    caught_nav_outline_outlives_the_game();
}

}  // TEST_SUITE

}  // namespace skynet_tests
