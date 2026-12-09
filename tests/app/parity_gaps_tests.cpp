// Port of C# tests for the 1.6 parity gaps: climbing out of a parked HK
// (DmGameTests, 648db0bd), a two-key action's keys stable on restart
// (MenuTests.EachStartShowsTheSameKeys, 9ddc6110) and the deathmatch board at
// its own scale (DmHudLayoutTests, d7c1f3cc).

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/net/net_address.h"
#include "retroeng/platform/bindings.h"
#include "retroeng/platform/input.h"
#include "retroeng/render/bitmap_font.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "assets/missions/mission_table.h"
#include "gameplay/enemies/robot_nav.h"
#include "gameplay/enemies/robots.h"
#include "ui/hud/dos_hud.h"
#include "gameplay/hud/hud_font.h"
#include "ui/hud/modern_layout.h"
#include "world/navigation/nav_mesh.h"
#include "net/dm_game.h"
#include "ui/hud/dm_hud.h"
#include "net/dm_run_options.h"
#include "net/dm_state.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"

namespace skynet_tests {

using namespace skynet::net;
using skynet::hud::BoardLayout;
using skynet::hud::DmHudLayout;
using retroeng::Vec3;
using skynet::missions::VehicleMode;

namespace {

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (skipped otherwise).
std::unique_ptr<skynet::formats::GameData> real_data() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    const std::string dir = value != nullptr ? value : std::string();
#endif
    if (dir.empty()) {
        return nullptr;
    }
    return skynet::formats::GameData::open(dir);
}

/// Climbing out of a parked HK puts the soldier clear of its hull: DOS's 20
/// across lies inside the parked model's collider, which the clear-spawn
/// nudge cannot see from inside.
void out_of_an_hk_clear_of_hull() {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (!data) {
        return;
    }

    skynet::campaign::GameSession session(*data);
    skynet::vehicles::VehicleRig rig(session);  // the app's ride
    DmRunOptions options;
    options.host_map = 605;
    options.port = 0;
    retroeng::net::IpAddress loopback;
    CHECK(retroeng::net::IpAddress::try_parse("127.0.0.1", loopback));
    options.bind = loopback;
    options.discovery = false;
    options.name = "HOST";
    std::string error;
    std::unique_ptr<DmGame> game = DmGame::start_host(session, options, &error);
    CHECK(game != nullptr);
    if (!game) {
        return;
    }

    const auto hk_of = [&game]() -> std::optional<DmVehicle> {
        for (const DmVehicle& v : game->vehicles()) {
            if (v.kind == VehicleMode::Hk) {
                return v;
            }
        }
        return std::nullopt;
    };
    const std::optional<DmVehicle> parked = hk_of();
    CHECK(parked.has_value());
    if (!parked) {
        return;
    }
    session.player().position = parked->position;

    CHECK(game->use_vehicle());  // board
    CHECK_EQ(game->local_id(), hk_of()->driver);
    CHECK(game->use_vehicle());  // leave
    const DmVehicle hk = *hk_of();
    CHECK_EQ(0, hk.driver);

    // In the hull's frame: across (its right) and along; the parked HK is
    // ±50 x ±115 (0x51FFE).
    constexpr float half_across = 50.0f;
    constexpr float half_along = 115.0f;
    const float radius = skynet::player::PlayerController::body_radius;
    const Vec3 d = session.player().position - hk.position;
    const Vec3 right{std::cos(hk.yaw), 0.0f, -std::sin(hk.yaw)};
    const Vec3 ahead{-std::sin(hk.yaw), 0.0f, -std::cos(hk.yaw)};
    const float across = std::abs(d.x * right.x + d.z * right.z);
    const float along = std::abs(d.x * ahead.x + d.z * ahead.z);
    CHECK((across > half_across + radius || along > half_along + radius));
}

/// Three starts on one settings file: a box keeps its key (REVERSE stays S,
/// not DOWN every other run).
void each_start_same_keys() {
    using retroeng::platform::InputBindings;
    using retroeng::platform::Rebind;

    const skynet::campaign::CampaignControls controls =
        skynet::campaign::CampaignControls::create();
    retroeng::platform::Input first(&controls.actions);
    InputBindings first_binds(first);
    auto saved = Rebind::snapshot(first_binds);
    const std::vector<std::string> back_keys{"S", "Down"};

    constexpr int runs = 3;
    for (int run = 0; run < runs; ++run) {
        retroeng::platform::Input input(&controls.actions);
        InputBindings binds(input);
        Rebind::restore(binds, saved);
        CHECK(input.bindings(controls.back) == back_keys);
        saved = Rebind::snapshot(binds);
    }
}

/// DmHud's board scale: a DOS pixel is height / 300 screen pixels, whole
/// font pixels; at it 16 players fit 60 % of the width and the view.
void board_fits_six_tenths() {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (!data) {
        return;
    }

    namespace hud = skynet::hud;
    struct Screen {
        int width;
        int height;
        bool hi_res;
    };
    const Screen screens[] = {
        {1280, 720, false},  {1280, 720, true},   {1920, 1080, false},
        {1920, 1080, true},  {1920, 1200, true},  {2560, 1440, false},
        {2560, 1440, true},  {3440, 1440, false}, {1280, 960, false},
    };
    constexpr float lines_per_dos = 300.0f;
    constexpr float max_width = 0.6f;
    constexpr int players = 16;

    std::optional<retroeng::render::BitmapFont> big =
        hud::load_font(*data, "FONT0000.FNT");
    CHECK(big.has_value());
    std::vector<std::string> names;
    for (int i = 1; i <= players; ++i) {
        names.push_back("PLAYER " + std::to_string(i));
    }
    const std::vector<std::string> heads{
        "ICE'S GAME", "MAP.607 Terminator Outpost   BALANCED CLASSES"};

    for (const Screen& s : screens) {
        const int grid = s.hi_res ? 2 : 1;
        const int text = s.hi_res ? hud::hi_res_font(hud::hud_text)
                                  : hud::hud_text;
        std::optional<retroeng::render::BitmapFont> font =
            hud::load_font(*data, hud::font_file_name(text));
        CHECK(font.has_value());
        if (!font || !big) {
            return;
        }

        const int pixel = std::max(
            1, static_cast<int>(std::round(static_cast<float>(s.height) /
                                           lines_per_dos)) /
                   grid);
        const DmHudLayout l(*font, *big, pixel, grid, s.width, s.height);
        const BoardLayout board = l.board(heads, names, players);
        CHECK(board.box.width <= static_cast<float>(s.width) * max_width);
        CHECK((board.box.x >= 0.0f && board.box.y >= 0.0f &&
               board.box.right() <= static_cast<float>(s.width) &&
               board.box.bottom() <= static_cast<float>(l.view_bottom)));
        CHECK(pixel >=
              hud::ModernLayout::for_size(s.width, s.height).text_pixel(grid));
    }
}

/// ROBOT AI IMPROVED bakes MAP.210's walker meshes from the level alone, as
/// C# does (GameSession.StaticWorld): the behaviour's doors and movers are
/// left out. C# 1.6.2 (300db06) bakes 134 012 triangles there; the doors made
/// it 135 920 and every walker took other paths from the first tick.
void robot_nav_static_level() {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (!data) {
        return;
    }

    constexpr std::size_t cs_triangles = 134012;
    skynet::campaign::GameSession session(*data);
    session.set_robot_ai(skynet::enemies::RobotAi::Improved);
    const std::optional<skynet::missions::Mission> mission =
        session.table().by_number(1);
    CHECK(mission.has_value());
    if (!mission) {
        return;
    }

    session.start_mission(*mission);
    const skynet::enemies::RobotNav* nav =
        session.robots() != nullptr ? session.robots()->nav() : nullptr;
    CHECK((nav != nullptr && !nav->meshes().empty()));
    if (nav == nullptr) {
        return;
    }

    const retroeng::physics::CollisionWorld* level = session.static_world();
    CHECK(level != nullptr);
    if (level == nullptr) {
        return;
    }

    const std::uint64_t source = skynet::navigation::NavMesh::hash(*level);
    CHECK(source != skynet::navigation::NavMesh::hash(session.world()));
    for (const auto& mesh : nav->meshes()) {
        CHECK_EQ(source, mesh->source());
    }

    // The whole map's box, as the bake gathers it.
    retroeng::physics::Box box = retroeng::physics::Box::empty();
    for (const retroeng::physics::TriangleSource* part : level->sources()) {
        box.min = retroeng::min(box.min, part->bounds().min);
        box.max = retroeng::max(box.max, part->bounds().max);
    }
    std::vector<retroeng::physics::Triangle> triangles;
    level->gather(box, triangles);
    CHECK_EQ(cs_triangles, triangles.size());
}

}  // namespace

TEST_SUITE("parity_gaps") {

TEST_CASE("parity_gaps: out of an hk clear of hull") {
    out_of_an_hk_clear_of_hull();
}

TEST_CASE("parity_gaps: each start same keys") {
    each_start_same_keys();
}

TEST_CASE("parity_gaps: board fits six tenths") {
    board_fits_six_tenths();
}

TEST_CASE("parity_gaps: robot nav static level") {
    robot_nav_static_level();
}

}  // TEST_SUITE

}  // namespace skynet_tests
