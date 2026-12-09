// Options parse tests (SkyNet.App/Options.cs) and AppTools' helpers
// (SkyNet.App/AppTools.cs).

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "retroeng/core/job_system.h"
#include "retroeng/core/loop.h"
#include "retroeng/core/phase_ref.h"
#include "retroeng/platform/head_look.h"
#include "retroeng/platform/head_pose.h"
#include "app/app_tools.h"
#include "app/frame_snapshot.h"
#include "app/dev_overlay.h"
#include "app/options.h"
#include "editor/editor_options.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "settings/menu_settings.h"
#include "gameplay/weapons/weapon_system.h"
#include "support/test_support.h"
#include "gameplay/campaign/campaign_controls.h"

namespace skynet_tests {
namespace {

using skynet::app::AppTools;
using skynet::app::LoopThreads;
using skynet::app::Options;

std::optional<Options> parse(const std::vector<std::string>& args,
                             std::string& error) {
    return Options::parse(args, error);
}

/// --fire-demo is the player's own input, so a recording holds it.
void fire_demo_test() {
    const auto controls = skynet::campaign::CampaignControls::create();
    const auto input = [&controls](int played) {
        return controls.weapon_input(
            controls.with_fire_demo(retroeng::TickInput{}, played));
    };
    CHECK(!input(19).fire);
    CHECK((input(20).fire && !input(20).throw_item));
    CHECK((input(30).fire && input(30).throw_item));
    CHECK_EQ(14, input(30).select_thrown);
    CHECK(input(79).fire);
    CHECK(!input(80).fire);
}

/// A dead overlay is no profiler's backend.
void overlay_profiler_test() {
    Options options;
    options.debug_overlay = true;
    skynet::settings::MenuSettings settings;
    const std::string path;
    {
        skynet::app::DevOverlay overlay(options, settings, path);
        overlay.start();
        CHECK(retroeng::Prof::backend() != nullptr);
    }
    CHECK(retroeng::Prof::backend() == nullptr);
}

/// Every "docs/NAME.md" a --help names is a doc of the checkout, and the
/// section quoted after it ("docs/command-line.md \"Dedicated server\"") one
/// of its headings.
void help_links_test() {
    const std::filesystem::path docs =
        std::filesystem::path(SKYNET_TEST_SOURCE).parent_path() / "docs";
    const std::regex link(R"re(docs/([\w./-]+\.md)(?: "([^"]+)")?)re");

    for (const std::string& help :
         {std::string(Options::help()),
          skynet::editor::EditorOptions::help()}) {
        for (auto it = std::sregex_iterator(help.begin(), help.end(), link);
             it != std::sregex_iterator(); ++it) {
            const std::filesystem::path doc = docs / (*it)[1].str();
            INFO("help names " << (*it)[0].str());
            CHECK(std::filesystem::is_regular_file(doc));
            if (!(*it)[2].matched || !std::filesystem::is_regular_file(doc)) {
                continue;
            }

            std::ifstream in(doc);
            std::stringstream text;
            text << in.rdbuf();
            const std::regex heading("(^|\n)#+ " + (*it)[2].str() + "\r?\n");
            CHECK(std::regex_search(text.str(), heading));
        }
    }
}

void options_test() {
    for (const char* flag : {"--novsync", "--no-vsync"}) {
        std::string error;
        const std::optional<Options> o = parse({flag}, error);
        CHECK((o.has_value() && o->no_vsync));
    }

    {
        std::string error;
        const std::optional<Options> o = parse({}, error);
        CHECK(o.has_value());
        CHECK(error.empty());
        CHECK(!o->data);
        CHECK(!o->map);
        CHECK_EQ(Options::default_map, o->map_or_default());
        CHECK_EQ(std::numeric_limits<int>::max(), o->frames);
        CHECK(o->gpu == skynet::menu::default_gpu(
                           retroeng::platform::os_info::current()));
        using retroeng::platform::Os;
        CHECK(skynet::menu::default_gpu(Os::Windows) ==
              retroeng::render::GpuBackend::Vulkan);
        CHECK(skynet::menu::default_gpu(Os::Linux) ==
              retroeng::render::GpuBackend::Auto);
        CHECK(o->threads == LoopThreads::Split);
        CHECK(!o->offscreen);
        CHECK(!o->no_sound);
        CHECK_EQ(30, o->walk_every);
        CHECK_EQ(60, o->capture_fps);
    }

    {
        std::string error;
        const std::optional<Options> o = parse(
            {"--data", "C:/gamedata", "--map", "605", "--mission", "3",
             "--pos", "1,2,3", "--yaw", "90", "--pitch", "-10", "--detail",
             "med", "--difficulty", "high", "--screenshot", "a.bmp",
             "--no-mods", "--fullscreen", "--freeze", "--touch"},
            error);
        CHECK(o.has_value());
        CHECK_EQ(std::string("C:/gamedata"), o->data.value_or(""));
        CHECK_EQ(605, o->map.value_or(0));
        CHECK_EQ(3, o->mission.value_or(0));
        CHECK(o->position.has_value());
        CHECK_EQ(1.0f, o->position->x);
        CHECK_EQ(2.0f, o->position->y);
        CHECK_EQ(3.0f, o->position->z);
        CHECK_EQ(90.0f, o->yaw.value_or(0.0f));
        CHECK_EQ(-10.0f, o->pitch.value_or(0.0f));
        CHECK(o->detail == skynet::Detail::Medium);
        CHECK(o->difficulty == skynet::enemies::DifficultyLevel::High);
        CHECK_EQ(std::string("a.bmp"), o->screenshot.value_or(""));
        CHECK_EQ(60, o->frames);
        CHECK(o->mod.has_value());
        CHECK(o->mod->empty());
        CHECK(o->fullscreen);
        CHECK(o->freeze);
        CHECK(o->touch);
    }

    {
        std::string error;
        const std::optional<Options> o = parse({"--width", "1920"}, error);
        CHECK(o.has_value());
        CHECK_EQ(1920, o->width.value_or(0));
        CHECK_EQ(1080, o->height.value_or(0));
    }
    {
        std::string error;
        const std::optional<Options> o = parse({"--height", "1080"}, error);
        CHECK(o.has_value());
        CHECK_EQ(1920, o->width.value_or(0));
        CHECK_EQ(1080, o->height.value_or(0));
    }
    {
        std::string error;
        const std::optional<Options> o = parse({"--width", "10"}, error);
        CHECK(!o.has_value());
        CHECK(error.find("Bad command line:") != std::string::npos);
    }

    {
        std::string error;
        const std::optional<Options> o =
            parse({"--capture", "frames", "--capture-fps", "30",
                   "--capture-frames", "120"},
                  error);
        CHECK(o.has_value());
        CHECK_EQ(std::string("frames"), o->capture.value_or(""));
        CHECK_EQ(30, o->capture_fps);
        CHECK_EQ(120, o->frames);
        CHECK(o->threads == LoopThreads::Single);
        CHECK(o->no_vsync);
    }

    {
        std::string error;
        const std::optional<Options> o =
            parse({"--stereo", "sbs", "--viewer", "Cardboard2", "--head",
                   "SCRIPTED", "--aim", "Decoupled", "--stereo-grid",
                   "--canvas-depth", "250", "--screen-mm", "63.5"},
                  error);
        CHECK(o.has_value());
        CHECK(o->stereo.has_value());
        CHECK_EQ(std::string("cardboard2"), o->viewer.value_or(""));
        CHECK(o->head == retroeng::platform::HeadTracking::Scripted);
        CHECK(o->aim == retroeng::platform::AimCoupling::Decoupled);
        CHECK(o->stereo_grid);
        CHECK_EQ(250, o->canvas_depth.value_or(0));
        CHECK_EQ(63.5f, o->screen_mm.value_or(0.0f));
    }
    {
        std::string error;
        const std::optional<Options> o =
            parse({"--stereo", "sideways"}, error);
        CHECK(!o.has_value());
        CHECK(error.find("--stereo takes") != std::string::npos);
    }

    {
        std::string error;
        CHECK(!parse({"--gpu", "vulcan"}, error).has_value());
        CHECK(error.find("--gpu takes") != std::string::npos);
    }

    {
        std::string error;
        const std::optional<Options> o =
            parse({"--gpu", "vulkan", "--shadows", "low", "--aa", "msaa4",
                   "--renderer", "ascii", "--look", "enhanced", "--hud",
                   "modern", "--workers", "1000"},
                  error);
        CHECK(o.has_value());
        CHECK(o->gpu == retroeng::render::GpuBackend::Vulkan);
        CHECK(o->shadows == retroeng::render::ShadowQuality::Low);
        CHECK(o->anti_aliasing == retroeng::render::AntiAliasing::Msaa4);
        CHECK(o->style == retroeng::render::RenderStyle::Ascii);
        CHECK(o->look == skynet::Look::Enhanced);
        CHECK(o->hud_style == skynet::hud::HudStyle::Modern);
        CHECK_EQ(retroeng::JobSystem::max_workers, o->workers.value_or(-1));
    }

    {
        std::string error;
        const std::optional<Options> o =
            parse({"--music-wav", "song.wav", "12.5", "--walk-to", "10,20",
                   "--walk-run", "--walk-every", "0"},
                  error);
        CHECK(o.has_value());
        CHECK_EQ(std::string("song.wav"), o->music_wav->path);
        CHECK_EQ(12.5, o->music_wav->seconds);
        CHECK_EQ(10.0f, o->walk_to->x);
        CHECK_EQ(20.0f, o->walk_to->y);
        CHECK(o->walk_run);
        CHECK_EQ(1, o->walk_every);
    }
    {
        std::string error;
        const std::optional<Options> o = parse({"--music-wav", "song.wav"},
                                               error);
        CHECK(o.has_value());
        CHECK_EQ(30.0, o->music_wav->seconds);
    }

    {
        std::string error;
        CHECK(!parse({"--frobnicate"}, error).has_value());
        CHECK_EQ(std::string("Unknown option --frobnicate"), error);
    }
    {
        std::string error;
        CHECK(!parse({"--mission"}, error).has_value());
        CHECK(error.find("Bad command line:") != std::string::npos);
    }
    {
        std::string error;
        CHECK(!parse({"--pos", "1,2"}, error).has_value());
        CHECK(error.find("Bad command line:") != std::string::npos);
    }
    {
        std::string error;
        const std::optional<Options> o =
            parse({"--bind", "127.0.0.1", "--master", "master:27888"}, error);
        CHECK(o.has_value());
        CHECK_EQ(std::string("127.0.0.1"), o->net_bind.value_or(""));
        CHECK_EQ(std::string("master:27888"), o->net_master.value_or(""));
    }
    {
        std::string error;
        CHECK(!parse({"--bind", "300.1.1.1"}, error).has_value());
        CHECK(!parse({"--bind", "not an address"}, error).has_value());
    }

    {
        std::string error;
        const std::optional<Options> o =
            parse({"--mod", "one,two", "--mods-dir", "."}, error);
        CHECK(o.has_value());
        CHECK_EQ(std::string("one,two"), o->mod.value_or(""));
        CHECK(o->mods_dir.has_value());
        CHECK(o->mods_dir->size() >= 1);
    }

    {
        std::string error;
        const std::optional<Options> o = parse({"--walk-test", "60",
                                                "--fire-test", "--churn"},
                                               error);
        CHECK(o.has_value());
        CHECK_EQ(60, o->walk_test.value_or(0));
        CHECK(o->fire_test);
        CHECK(o->churn);
    }

#if defined(_WIN32)
    {
        _putenv_s("SKYNET_OFFSCREEN", "1");
        std::string error;
        const std::optional<Options> o = parse({}, error);
        _putenv_s("SKYNET_OFFSCREEN", "");
        CHECK(o.has_value());
        CHECK(o->offscreen);
        CHECK(o->no_sound);
        CHECK(o->no_music);
    }
#endif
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

void app_tools_test() {
    // The compass angles the aim and the markers go through.
    CHECK_EQ(0.0f, AppTools::wrap(0.0f));
    CHECK_EQ(90.0f, AppTools::wrap(90.0f));
    CHECK_EQ(0.0f, AppTools::wrap(360.0f));
    CHECK_EQ(180.0f, AppTools::wrap(180.0f));
    CHECK_EQ(180.0f, AppTools::wrap(-180.0f));
    CHECK_EQ(170.0f, AppTools::wrap(-190.0f));
    CHECK_EQ(0.0f, AppTools::wrap(-360.0f));

    // One console pixel is one screen pixel up to 1080 lines, two to 1800.
    CHECK(std::fabs(AppTools::console_pixel(720) - 0.5f) < 1e-6f);
    CHECK(std::fabs(AppTools::console_pixel(1080) - 360.0f / 1080.0f) < 1e-5f);
    CHECK(std::fabs(AppTools::console_pixel(1800) - 720.0f / 1800.0f) < 1e-5f);
    CHECK(std::fabs(AppTools::console_pixel(0) - 360.0f) < 1e-6f);

    // A settings file's window.
    {
        skynet::settings::MenuSettings settings;
        settings.window_mode = skynet::WindowMode::Windowed;
        settings.set_window_size({960, 540});
        const retroeng::platform::DisplaySetup setup =
            AppTools::display_of(settings);
        CHECK(setup.fullscreen == retroeng::platform::Fullscreen::Off);
        CHECK_EQ(960, setup.window.width);
        CHECK_EQ(540, setup.window.height);
        CHECK(!setup.exclusive.has_value());

        settings.window_mode = skynet::WindowMode::Borderless;
        CHECK(AppTools::display_of(settings).fullscreen ==
              retroeng::platform::Fullscreen::Desktop);

        settings.window_mode = skynet::WindowMode::Fullscreen;
        settings.set_fullscreen_size(
            retroeng::platform::Resolution{1920, 1080});
        const retroeng::platform::DisplaySetup full =
            AppTools::display_of(settings);
        CHECK(full.fullscreen == retroeng::platform::Fullscreen::Exclusive);
        CHECK(full.exclusive.has_value());
        CHECK_EQ(1920, full.exclusive->width);
        CHECK_EQ(1080, full.exclusive->height);
    }

    {
        // In logs/ beside the settings file (made for the first save).
        const std::filesystem::path folder =
            std::filesystem::temp_directory_path() / "skynet-history-test";
        const std::filesystem::path history(AppTools::console_history_path(
            (folder / "settings.json").string()));
        CHECK_EQ(std::string("console-history.txt"),
                 history.filename().string());
        CHECK_EQ(folder / "logs", history.parent_path());
        std::filesystem::remove_all(folder);
    }

    // One shot's report, as --fire-test prints it.
    {
        skynet::weapons::ShotReport report;
        report.what = "wall";
        report.point = retroeng::Vec3{1.0f, 2.0f, 3.0f};
        CHECK_EQ(std::string("-: wall at 1.0,2.0,3.0 ground/geometry"),
                 AppTools::describe(report));
        report.owner = 0x42;
        report.points = 12.5f;
        CHECK_EQ(std::string("-: wall at 1.0,2.0,3.0 owner 0x42 12.5 points"),
                 AppTools::describe(report));
    }

    // The map's north offset: the first type-7 marker, or 0.
    const std::string dir = real_data_folder();
    if (!dir.empty()) {
        const std::unique_ptr<skynet::formats::GameData> data =
            skynet::formats::GameData::open(dir);
        CHECK(data != nullptr);
        if (data) {
            const std::optional<skynet::formats::MapFile> map =
                data->load_map(210);
            CHECK(map.has_value());
            if (map) {
                const int north = AppTools::north_offset(*map);
                CHECK(north >= 0);
                CHECK(north < 360);
            }
        }
    }
}

void frame_snapshot_test() {
    // A fresh frame draws nothing and carries no path.
    skynet::app::FrameSnapshot frame;
    CHECK(!frame.live);
    CHECK(frame.width == 0);
    CHECK(frame.height == 0);
    CHECK(frame.level == nullptr);
    CHECK(!frame.cockpit);
    CHECK(!frame.deathmatch);
    CHECK(!frame.overlay_on);
    CHECK(frame.overlay_lines.empty());
    CHECK(frame.lights.empty());
    CHECK(!frame.shot.has_value());
    CHECK(!frame.capture_shot.has_value());
    CHECK(!frame.banner.has_value());
    CHECK(!frame.banner_text.has_value());
    CHECK(!frame.fps_text.has_value());
    CHECK(!frame.pointer.has_value());
    CHECK(frame.drops.empty());
    CHECK(frame.dm_items.empty());
    CHECK(!frame.view_model.visible());
    CHECK(frame.hud_style == skynet::hud::HudStyle::Classic);
    // Caught before any change: the world's first epochs.
    CHECK(frame.epochs == skynet::app::WorldGate().now());
}

void scope_ramp_test() {
    // AppHost.Scope.cs's ScopeRemap: a pixel's average byte k is a 6-bit
    // brightness k / 4, its green index clamp(0xbe - k / 4 * 2/5, 0xb2, 0xbe),
    // its colour the palette's at that index.
    std::vector<std::uint8_t> raw(skynet::formats::Palette::raw_size, 0);
    for (int i = 0; i < skynet::formats::Palette::colors; ++i) {
        raw[static_cast<std::size_t>(i) * 3] = static_cast<std::uint8_t>(i & 63);
        raw[static_cast<std::size_t>(i) * 3 + 1] =
            static_cast<std::uint8_t>((i * 7) & 63);
    }
    const auto palette = skynet::formats::Palette::parse(raw);
    CHECK(palette.has_value());
    if (!palette) {
        return;
    }

    const std::vector<std::uint8_t> ramp =
        skynet::app::AppTools::scope_ramp(*palette);
    CHECK_EQ(static_cast<std::size_t>(skynet::formats::Palette::colors) * 4,
             ramp.size());
    const int cases[][2] = {{0, 0xbe}, {80, 0xb6}, {255, 0xb2}, {40, 0xba}};
    for (const auto& c : cases) {
        const std::size_t at = static_cast<std::size_t>(c[0]) * 4;
        CHECK_EQ(static_cast<int>(palette->r(c[1])), static_cast<int>(ramp[at]));
        CHECK_EQ(static_cast<int>(palette->g(c[1])),
                 static_cast<int>(ramp[at + 1]));
        CHECK_EQ(static_cast<int>(palette->b(c[1])),
                 static_cast<int>(ramp[at + 2]));
        CHECK_EQ(255, static_cast<int>(ramp[at + 3]));
    }
}

}  // namespace

/// A change drains the frame build first, then moves its phase's epoch: a
/// frame caught before it no longer matches (AppHost::build_frame's check).
void world_gate_test() {
    using skynet::app::WorldChange;
    using skynet::app::WorldEpochs;
    using skynet::app::WorldGate;

    int drains = 0;
    WorldEpochs at_drain;
    // MSVC refuses a lambda naming the variable it initialises (C2326).
    const WorldGate* drained = nullptr;
    WorldGate gate([&] {
        ++drains;
        at_drain = drained->now();
    });
    drained = &gate;
    const WorldEpochs caught = gate.now();
    gate.change(WorldChange::Map);
    CHECK_EQ(1, drains);
    CHECK(at_drain == caught);
    CHECK(gate.now() != caught);
    CHECK_EQ(caught.map + 1, gate.now().map);
    CHECK_EQ(caught.session, gate.now().session);

    // A new game frees every phase below it.
    const WorldEpochs game = gate.now();
    gate.change(WorldChange::Session);
    const WorldEpochs next = gate.now();
    CHECK((next.session != game.session && next.map != game.map &&
           next.dm != game.dm && next.mods != game.mods));

    // A look or a loading screen only drains.
    gate.change(WorldChange::View);
    CHECK_EQ(3, drains);
    CHECK(gate.now() == next);

    // A PhaseRef into a phase's data goes stale with its phase, not before:
    // a map change leaves the session's, a new game ends both.
    const int data = 1;
    const retroeng::PhaseRef<const int> on_map(
        &data, &gate.clock(WorldChange::Map));
    const retroeng::PhaseRef<const int> on_session(
        &data, &gate.clock(WorldChange::Session));
    CHECK((on_map.fresh() && on_session.fresh()));
    gate.change(WorldChange::Map);
    CHECK(!on_map.fresh());
    CHECK(on_session.fresh());
    gate.change(WorldChange::Session);
    CHECK(!on_session.fresh());
}

TEST_SUITE("app") {

TEST_CASE("app: options test") {
    options_test();
}

TEST_CASE("app: help links test") {
    help_links_test();
}

TEST_CASE("app: overlay profiler test") {
    overlay_profiler_test();
}

TEST_CASE("app: fire demo test") {
    fire_demo_test();
}

TEST_CASE("app: app tools test") {
    app_tools_test();
}

TEST_CASE("app: frame snapshot test") {
    frame_snapshot_test();
}

TEST_CASE("app: world gate test") {
    world_gate_test();
}

TEST_CASE("app: scope ramp test") {
    scope_ramp_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
