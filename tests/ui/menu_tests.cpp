// Tests for the Menu port's foundation: Pilot, the deathmatch protocol's
// constants and text cleaning, the avatar table, master addresses, the settings
// file, menu input, list scrolling and view styles.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "retroeng/platform/bindings.h"
#include "retroeng/platform/gamepad_map.h"
#include "retroeng/platform/head_look.h"
#include "retroeng/platform/head_pose.h"
#include "retroeng/platform/input.h"
#include "gameplay/campaign/pilot.h"
#include "ui/menu/detail_guess.h"
#include "ui/menu/list_scroll.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_layout.h"
#include "settings/menu_settings.h"
#include "assets/mods/mod_rules.h"
#include "ui/menu/gameplay_screen.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/mods_screen.h"
#include "ui/menu/mouse_screen.h"
#include "ui/menu/screens.h"
#include "ui/menu/title_art.h"
#include "ui/menu/view_styles.h"
#include "net/dm_avatar_table.h"
#include "net/dm_protocol.h"
#include "net/master_addresses.h"
#include "support/test_support.h"
#include "ui/menu/display_modes.h"

namespace skynet_tests {

namespace {

using skynet::settings::MenuSettings;
using skynet::settings::NetMenuSettings;
using skynet::settings::SaveResult;
using skynet::settings::ScreenBrightness;
using skynet::settings::SettingsStore;

bool near(float a, float b) { return std::fabs(a - b) <= 1e-5f; }

std::string temp_path(const char* suffix) {
    static std::mt19937 random(std::random_device{}());
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path();
    return (folder / ("skynet_menu_" + std::to_string(random()) + suffix))
        .string();
}

void write_text(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

void test_pilot() {
    using skynet::campaign::Pilot;
    CHECK_EQ(std::string("JAN"), Pilot::clean("ja.n 12!", 17));
    CHECK_EQ(std::string("ABCDEF"), Pilot::clean("abcdefgh", 6));
    CHECK_EQ(std::string("Noname"), Pilot::capitalise("nONAME"));
    CHECK_EQ(std::string("Ice"), Pilot::capitalise("ICE"));

    const Pilot defaults = Pilot::defaults();
    CHECK_EQ(std::string("Noname"), defaults.name);
    CHECK_EQ(std::string("Ice"), defaults.call_sign);

    const Pilot given = Pilot::from_fields("kyle", "", defaults);
    CHECK_EQ(std::string("Kyle"), given.name);
    CHECK_EQ(std::string("Ice"), given.call_sign);

    const Pilot player{"Kyle", "Ice"};
    CHECK_EQ(std::string("Kyle (Ice) killed a T-800; #x #"),
             player.expand("#N (#C) killed a T-800; #x #"));
    CHECK_EQ(std::string("a met b"),
             player.expand("a met b", "Kyle", "Reese"));
    CHECK_EQ(std::string("Reese shot Kyle"),
             player.expand("#K shot #p", "Kyle", "Reese"));
}

void test_dm_protocol() {
    using namespace skynet::net;
    CHECK_EQ(9, DmProtocol::version);
    CHECK_EQ(std::string("SKYNET-DM"), std::string(DmProtocol::app_key));
    CHECK_EQ(27015, DmProtocol::default_port);
    CHECK_EQ(27016, DmProtocol::discovery_port);
    CHECK_EQ(16, DmProtocol::max_peers);

    CHECK(near(DmProtocol::speed_factor(DmClass::Human,
                                        DmClassRules::Balanced), 1.0f));
    CHECK(near(DmProtocol::speed_factor(DmClass::Terminator,
                                        DmClassRules::Dos), 1.0f));
    CHECK(near(DmProtocol::speed_factor(DmClass::Terminator,
                                        DmClassRules::Balanced),
               DmProtocol::balanced_machine_speed));

    CHECK_EQ(std::string("DOS"), DmProtocol::rules_name(DmClassRules::Dos));
    CHECK(DmProtocol::parse_rules(" BALANCED ") == DmClassRules::Balanced);
    CHECK(DmProtocol::parse_rules("dos") == DmClassRules::Dos);
    CHECK(!DmProtocol::parse_rules("arcade").has_value());

    CHECK_EQ(std::string("Kyle"), DmProtocol::clean_text("  Kyle \t", 16));
    CHECK_EQ(std::string("ab"),
             DmProtocol::clean_text("a\x01" "b", 16));
    CHECK_EQ(std::string("ab"), DmProtocol::clean_text("ab\x7f", 16));
    CHECK_EQ(std::string("abcdef"), DmProtocol::clean_text("abcdef", 6));
    CHECK_EQ(std::string("abc"), DmProtocol::clean_text("abc  ", 4));
    CHECK_EQ(std::string(""), DmProtocol::clean_text("   ", 16));
    CHECK_EQ(std::string(""), DmProtocol::clean_text("abc", 0));

    // A UTF-8 text keeps its two-byte letters and is cut by code points.
    CHECK_EQ(std::string("caf\xC3\xA9"), DmProtocol::clean_text("caf\xC3\xA9", 4));

    CHECK(DmProtocol::is_bad_char(0x1F));
    CHECK(DmProtocol::is_bad_char(0x202E));
    CHECK(!DmProtocol::is_bad_char('A'));

    CHECK(DmProtocol::sane_pos(retroeng::Vec3{1.0f, -2.0f, 3.0f}));
    CHECK(DmProtocol::sane_pos(
        retroeng::Vec3{DmProtocol::world_bound, 0.0f, 0.0f}));
    CHECK(!DmProtocol::sane_pos(
        retroeng::Vec3{DmProtocol::world_bound + 1.0f, 0.0f, 0.0f}));
    CHECK(!DmProtocol::sane_pos(retroeng::Vec3{
        std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}));

    CHECK(DmProtocol::vehicle_of(0) ==
          skynet::missions::VehicleMode::Foot);
    CHECK(DmProtocol::vehicle_of(1 << DmProtocol::vehicle_shift) ==
          skynet::missions::VehicleMode::Jeep);
    CHECK(DmProtocol::vehicle_of(2 << DmProtocol::vehicle_shift) ==
          skynet::missions::VehicleMode::Hk);
}

void test_avatar_table() {
    using namespace skynet::net;
    CHECK_EQ(13, DmAvatarTable::count);
    CHECK(DmAvatarTable::get(7).machine());
    CHECK(DmAvatarTable::get(13).machine());
    CHECK(!DmAvatarTable::get(1).machine());
    CHECK(DmAvatarTable::get(7).cls() == DmClass::Terminator);
    CHECK(DmAvatarTable::get(8).cls() == DmClass::Human);

    CHECK_EQ(1, DmAvatarTable::first_of(2));
    CHECK_EQ(4, DmAvatarTable::first_of(5));
    CHECK_EQ(8, DmAvatarTable::first_of(13));

    CHECK_EQ(1, DmAvatarTable::step(13, 1));
    CHECK_EQ(13, DmAvatarTable::step(1, -1));
    CHECK_EQ(12, DmAvatarTable::to_wire(13));
    CHECK_EQ(1, DmAvatarTable::from_wire(12, DmClass::Human));
    CHECK_EQ(13, DmAvatarTable::from_wire(12, DmClass::Terminator));

    CHECK_EQ(7, DmAvatarTable::for_class(DmClass::Terminator));
    CHECK_EQ(1, DmAvatarTable::for_class(DmClass::Human));
    CHECK_EQ(7, DmAvatarTable::resolve(3, DmClass::Terminator));
    CHECK_EQ(1, DmAvatarTable::resolve(7, DmClass::Human));
    CHECK_EQ(3, DmAvatarTable::resolve(3, DmClass::Human));

    CHECK_EQ(std::string("SOLDIER 2"), DmAvatarTable::get(2).name());
    CHECK_EQ(std::string("TERMINATOR 4"), DmAvatarTable::get(7).name());
    CHECK_EQ(std::string("WOMAN 1"), DmAvatarTable::get(8).name());

    CHECK_EQ(11, static_cast<int>(DmAvatarTable::of_class(DmClass::Human).size()));
    CHECK_EQ(2, static_cast<int>(DmAvatarTable::of_class(DmClass::Terminator).size()));
    CHECK(DmAvatarTable::get(9).skin_remap().has_value());
    CHECK(!DmAvatarTable::get(8).skin_remap().has_value());
}

void test_master_addresses() {
    using skynet::net::MasterAddresses;
    CHECK(MasterAddresses::usable("example.com"));
    CHECK(MasterAddresses::usable("example.com:27900"));
    CHECK(!MasterAddresses::usable(""));
    CHECK(!MasterAddresses::usable("example.com:0"));
    CHECK(!MasterAddresses::usable("example.com:70000"));
    CHECK(!MasterAddresses::usable("example.com:port"));

    const std::vector<std::string> list = MasterAddresses::parse(
        "# a comment\n"
        " master.example \n"
        "// another\n"
        "master.example\n"
        "second.example:27901 # trailing\n"
        "not a host\n"
        "\n");
    CHECK_EQ(3, static_cast<int>(list.size()));
    if (list.size() == 3) {
        CHECK_EQ(std::string("master.example"), list[0]);
        CHECK_EQ(std::string("second.example:27901"), list[1]);
        CHECK_EQ(std::string("not a host"), list[2]);
    }

    const auto picked =
        MasterAddresses::pick("", "settings.example", "missing-folder");
    CHECK(picked.has_value());
    if (picked.has_value()) {
        CHECK_EQ(std::string("settings.example"), *picked);
    }
    CHECK(!MasterAddresses::pick("", "", "missing-folder").has_value());
}

void test_settings_defaults() {
    const MenuSettings s;
    CHECK(s.detail == skynet::Detail::High);
    CHECK_EQ(16, s.sound_volume);
    CHECK_EQ(12, s.music_volume);
    CHECK(!s.reverse_stereo);
    CHECK(s.hud_art == skynet::HudArtSet::HiRes);
    CHECK(s.hud_style == skynet::hud::HudStyle::Classic);
    CHECK(s.ui_scale == skynet::hud::UiScale::Auto);
    CHECK(s.difficulty == skynet::enemies::DifficultyLevel::Medium);
    CHECK_EQ(1280, s.window_width);
    CHECK_EQ(720, s.window_height);
    CHECK(s.window_mode == skynet::WindowMode::Windowed);
    CHECK(!s.fullscreen_size().has_value());
    CHECK_EQ(1280, s.window_size().width);
    CHECK(s.vsync == retroeng::render::VSync::On);
#if !defined(__ANDROID__)
    CHECK_EQ(retroeng::render::Renderer::full_scale, s.render_scale);
#endif
    CHECK_EQ(100, s.brightness);
    CHECK(near(1.0f, s.gamma()));
    CHECK(s.look == skynet::Look::Original);
    CHECK(s.style == retroeng::render::RenderStyle::Default);
    CHECK(s.ascii_colour == retroeng::render::AsciiColour::Source);
    CHECK(s.shadows == retroeng::render::ShadowQuality::High);
    CHECK(s.anti_aliasing == retroeng::render::AntiAliasing::Fxaa);
    CHECK_EQ(256, s.light_budget);
    CHECK_EQ(100, s.ambient);
    CHECK(near(1.0f, s.ambient_scale()));
    CHECK(s.ambient_occlusion);
    CHECK(s.glow);
    CHECK(!s.black_sky);
    CHECK(s.relief == skynet::ReliefLevel::Low);
    CHECK(s.particles == skynet::ParticleLevel::High);
    CHECK(s.player_name.empty());
    CHECK(s.call_sign.empty());
    CHECK_EQ(std::string("off"), s.stereo);
    CHECK_EQ(std::string("generic"), s.viewer);
    CHECK(s.head_tracking == retroeng::platform::HeadTracking::Off);
    CHECK(s.aim == retroeng::platform::AimCoupling::Coupled);
    CHECK(s.screen_brightness == ScreenBrightness::Auto);
    CHECK_EQ(3, s.stereo_separation);
    CHECK_EQ(200, s.stereo_depth);
    CHECK_EQ(-1, s.workers);
    CHECK_EQ(3, s.mouse_h);
    CHECK_EQ(3, s.mouse_v);
    CHECK(near(1.0f, s.mouse_scale_x()));
    CHECK(near(1.0f, s.sound_gain()));
    CHECK(near(0.75f, s.music_gain()));
    CHECK_EQ(11, MenuSettings::mouse_lit(1));
    CHECK_EQ(1, MenuSettings::mouse_lit(11));
    CHECK_EQ(11, MenuSettings::mouse_value(1));
    CHECK_EQ(1, MenuSettings::mouse_value(11));
    CHECK_EQ(100, s.pad_h);
    CHECK_EQ(15, s.pad_dead_zone);
    CHECK(s.pad_sticks == retroeng::platform::PadSticks::LeftMoves);

    const NetMenuSettings net;
    CHECK_EQ(8, net.max_players);
    CHECK_EQ(20, net.time_limit);
    CHECK_EQ(20, net.frag_limit);
    CHECK_EQ(3, net.bots);
    CHECK_EQ(1, net.bot_skill);
    CHECK_EQ(27015, net.port);
    CHECK(net.classes == skynet::net::DmClassRules::Balanced);
    CHECK(!net.goal.has_value());
    CHECK(!net.replenish.has_value());
    CHECK(!net.items.has_value());
}

/// FULL PICKUPS defaults to TAKE and survives the file (issue #25).
void test_settings_full_pickups() {
    using skynet::campaign::FullPickups;
    CHECK(MenuSettings().full_pickups == FullPickups::Take);

    const std::string path = temp_path(".json");
    MenuSettings s;
    s.full_pickups = FullPickups::Leave;
    CHECK(SettingsStore::save(s, path) == SaveResult::Saved);
    CHECK(SettingsStore::load(path).full_pickups == FullPickups::Leave);
    std::filesystem::remove(path);
}

void test_settings_round_trip() {
    const std::string path = temp_path(".json");
    std::filesystem::remove(path);

    MenuSettings s;
    s.detail = skynet::Detail::Medium;
    s.sound_volume = 5;
    s.music_volume = 7;
    s.hud_art = skynet::HudArtSet::HiRes;
    s.hud_style = skynet::hud::HudStyle::Modern;
    s.ui_scale = skynet::hud::UiScale::X2;
    s.difficulty = skynet::enemies::DifficultyLevel::High;
    s.window_width = 1024;
    s.window_height = 768;
    s.window_mode = skynet::WindowMode::Borderless;
    s.set_fullscreen_size(retroeng::platform::Resolution{1920, 1080});
    s.vsync = retroeng::render::VSync::Off;
    s.render_scale = 150;
    s.brightness = 120;
    s.look = skynet::Look::Enhanced;
    s.style = retroeng::render::RenderStyle::Ascii;
    s.ascii_colour = retroeng::render::AsciiColour::Amber;
    s.shadows = retroeng::render::ShadowQuality::Off;
    s.anti_aliasing = retroeng::render::AntiAliasing::Msaa4;
    s.light_budget = 64;
    s.ambient = 150;
    s.ambient_occlusion = false;
    s.glow = false;
    s.black_sky = true;
    s.relief = skynet::ReliefLevel::High;
    s.particles = skynet::ParticleLevel::Low;
    s.player_name = "Kyle";
    s.call_sign = "Ripper";
    s.show_fps = true;
    s.workers = 4;
    s.debug_overlay = true;
    s.stereo = "sbs";
    s.stereo_separation = 10;
    s.stereo_depth = 300;
    s.canvas_depth = 50;
    s.viewer = "cardboard1";
    s.lens_k1 = 10;
    s.lens_k2 = 20;
    s.head_tracking = retroeng::platform::HeadTracking::Gyro;
    s.aim = retroeng::platform::AimCoupling::Decoupled;
    s.screen_brightness = ScreenBrightness::Percent75;
    s.mouse_h = 5;
    s.mouse_v = 7;
    s.mouse_invert_y = true;
    s.pad_h = 125;
    s.pad_v = 150;
    s.pad_invert_y = true;
    s.pad_dead_zone = 25;
    s.pad_vibration = true;
    s.pad_sticks = retroeng::platform::PadSticks::RightMoves;
    s.hires_notice_seen = true;
    s.mods = {"b", "a"};
    s.bindings["Fire"] = {"Space", "Mouse1"};
    s.pad_bindings["Fire"] = {"RT"};
    s.command_binds["F9"] = "stats";
    s.command_binds["f"] = "noclip";

    s.net.name = "Bob!";
    s.net.terminator = true;
    s.net.avatar = 13;
    s.net.arena = 3;
    s.net.max_players = 4;
    s.net.time_limit = 30;
    s.net.frag_limit = 50;
    s.net.goal = skynet::net::DmGoal::Kills;
    s.net.cheats = true;
    s.net.classes = skynet::net::DmClassRules::Dos;
    s.net.bots = 5;
    s.net.bot_skill = 2;
    s.net.port = 28000;
    s.net.replenish = false;
    s.net.items = std::map<std::string, int>{{"health", 3}, {"jeeps", 1}};
    s.net.address = "1.2.3.4:27016";
    s.net.master = "master.example:27900";
    s.net.public_game = true;
    s.net.dedicated = true;

    const std::string text = SettingsStore::serialize(s);
    CHECK(contains(text, "\"format\": \"skynet-cpp-settings\""));
    CHECK(contains(text, "\"version\": 2"));
    CHECK(contains(text, "\"detail\": \"Medium\""));
    CHECK(contains(text, "\"hudArt\": \"HiRes\""));
    CHECK(contains(text, "\"uiScale\": \"X2\""));
    CHECK(contains(text, "\"windowMode\": \"Borderless\""));
    CHECK(contains(text, "\"headTracking\": \"gyro\""));
    CHECK(contains(text, "\"aim\": \"decoupled\""));
    CHECK(contains(text, "\"screenBrightness\": \"percent75\""));
    CHECK(contains(text, "\"padSticks\": \"rightmoves\""));
    CHECK(contains(text, "\"classes\": \"dos\""));
    CHECK(contains(text, "\"goal\": 1"));
    CHECK(contains(text, "\"replenish\": false"));
    CHECK(contains(text, "\"health\": 3"));
    CHECK(contains(text, "\"reverseStereo\": false"));
    CHECK(contains(text, "\"commandBinds\": {"));
    CHECK(contains(text, "\"F9\": \"stats\""));
    CHECK(contains(text, "\"f\": \"noclip\""));
    CHECK_EQ(SettingsStore::text(s), text);

    CHECK(SettingsStore::is_own_or_absent(path));
    CHECK(SettingsStore::save(s, path) == SaveResult::Saved);
    CHECK(SettingsStore::is_own_or_absent(temp_path(".json")));

    const MenuSettings loaded = SettingsStore::load(path);
    CHECK(loaded.detail == s.detail);
    CHECK_EQ(s.sound_volume, loaded.sound_volume);
    CHECK_EQ(s.music_volume, loaded.music_volume);
    CHECK(loaded.hud_art == s.hud_art);
    CHECK(loaded.hud_style == s.hud_style);
    CHECK(loaded.ui_scale == s.ui_scale);
    CHECK(loaded.difficulty == s.difficulty);
    CHECK_EQ(s.window_width, loaded.window_width);
    CHECK_EQ(s.window_height, loaded.window_height);
    CHECK(loaded.window_mode == s.window_mode);
    CHECK(loaded.fullscreen_size().has_value());
    if (loaded.fullscreen_size().has_value()) {
        CHECK_EQ(1920, loaded.fullscreen_size()->width);
        CHECK_EQ(1080, loaded.fullscreen_size()->height);
    }
    CHECK(loaded.vsync == s.vsync);
    CHECK_EQ(s.render_scale, loaded.render_scale);
    CHECK_EQ(s.brightness, loaded.brightness);
    CHECK(loaded.look == s.look);
    CHECK(loaded.style == s.style);
    CHECK(loaded.ascii_colour == s.ascii_colour);
    CHECK(loaded.shadows == s.shadows);
    CHECK(loaded.anti_aliasing == s.anti_aliasing);
    CHECK_EQ(s.light_budget, loaded.light_budget);
    CHECK_EQ(s.ambient, loaded.ambient);
    CHECK_EQ(s.ambient_occlusion, loaded.ambient_occlusion);
    CHECK_EQ(s.glow, loaded.glow);
    CHECK_EQ(s.black_sky, loaded.black_sky);
    CHECK(loaded.relief == s.relief);
    CHECK(loaded.particles == s.particles);
    CHECK_EQ(s.player_name, loaded.player_name);
    CHECK_EQ(s.call_sign, loaded.call_sign);
    CHECK_EQ(s.show_fps, loaded.show_fps);
    CHECK_EQ(s.workers, loaded.workers);
    CHECK_EQ(s.debug_overlay, loaded.debug_overlay);
    CHECK_EQ(s.stereo, loaded.stereo);
    CHECK_EQ(s.stereo_separation, loaded.stereo_separation);
    CHECK_EQ(s.stereo_depth, loaded.stereo_depth);
    CHECK_EQ(s.canvas_depth, loaded.canvas_depth);
    CHECK_EQ(s.viewer, loaded.viewer);
    CHECK_EQ(s.lens_k1, loaded.lens_k1);
    CHECK_EQ(s.lens_k2, loaded.lens_k2);
    CHECK(loaded.head_tracking == s.head_tracking);
    CHECK(loaded.aim == s.aim);
    CHECK(loaded.screen_brightness == s.screen_brightness);
    CHECK_EQ(s.mouse_h, loaded.mouse_h);
    CHECK_EQ(s.mouse_v, loaded.mouse_v);
    CHECK_EQ(s.mouse_invert_y, loaded.mouse_invert_y);
    CHECK_EQ(s.pad_h, loaded.pad_h);
    CHECK_EQ(s.pad_v, loaded.pad_v);
    CHECK_EQ(s.pad_invert_y, loaded.pad_invert_y);
    CHECK_EQ(s.pad_dead_zone, loaded.pad_dead_zone);
    CHECK_EQ(s.pad_vibration, loaded.pad_vibration);
    CHECK(loaded.pad_sticks == s.pad_sticks);
    CHECK_EQ(s.hires_notice_seen, loaded.hires_notice_seen);
    CHECK(loaded.mods == s.mods);
    CHECK(loaded.bindings == s.bindings);
    CHECK(loaded.pad_bindings == s.pad_bindings);
    CHECK(loaded.command_binds == s.command_binds);

    CHECK_EQ(s.net.name, loaded.net.name);
    CHECK_EQ(s.net.terminator, loaded.net.terminator);
    CHECK_EQ(s.net.avatar, loaded.net.avatar);
    CHECK_EQ(s.net.arena, loaded.net.arena);
    CHECK_EQ(s.net.max_players, loaded.net.max_players);
    CHECK_EQ(s.net.time_limit, loaded.net.time_limit);
    CHECK_EQ(s.net.frag_limit, loaded.net.frag_limit);
    CHECK(loaded.net.goal == s.net.goal);
    CHECK_EQ(s.net.cheats, loaded.net.cheats);
    CHECK(loaded.net.classes == s.net.classes);
    CHECK_EQ(s.net.bots, loaded.net.bots);
    CHECK_EQ(s.net.bot_skill, loaded.net.bot_skill);
    CHECK_EQ(s.net.port, loaded.net.port);
    CHECK(loaded.net.replenish == s.net.replenish);
    CHECK(loaded.net.items == s.net.items);
    CHECK_EQ(s.net.address, loaded.net.address);
    CHECK_EQ(s.net.master, loaded.net.master);
    CHECK_EQ(s.net.public_game, loaded.net.public_game);
    CHECK_EQ(s.net.dedicated, loaded.net.dedicated);

    // A second save writes the same file.
    CHECK_EQ(text, SettingsStore::serialize(loaded));
    CHECK(SettingsStore::save(loaded, path) == SaveResult::Saved);

    std::filesystem::remove(path);
}

void test_settings_load_rules() {
    const std::string path = temp_path(".json");
    write_text(path,
               "{\n"
               "  \"format\": \"skynet-cpp-settings\",\n"
               "  \"version\": 1,\n"
               "  \"detail\": \"Nonsense\",\n"
               "  \"soundVolume\": 99,\n"
               "  \"lightBudget\": 128,\n"
               "  \"brightness\": 500,\n"
               "  \"ambient\": 10,\n"
               "  \"renderScale\": 75,\n"
               "  \"particles\": \"high\",\n"
               "  \"screenBrightness\": \"MAX\",\n"
               "  \"relief\": \"Medium\",\n"
               "  \"surfaceRelief\": true,\n"
               "  \"mouseH\": 0,\n"
               "  \"padH\": 1000,\n"
               "  \"workers\": 1000,\n"
               "  \"reverseStereo\": true,\n"
               "  \"playerName\": \"ky.le!\",\n"
               "  \"mods\": [\"ok\", \"../bad\", 5],\n"
               "  \"net\": {\"classes\": \"weird\", \"goal\": 9, \"avatar\": 99,"
               " \"port\": 80}\n"
               "}");

    const MenuSettings defaults;
    const MenuSettings s = SettingsStore::load(path);
    CHECK(s.detail == defaults.detail);
    CHECK_EQ(defaults.sound_volume, s.sound_volume);
    CHECK_EQ(defaults.light_budget, s.light_budget);
    CHECK_EQ(defaults.brightness, s.brightness);
    CHECK_EQ(defaults.ambient, s.ambient);
    CHECK_EQ(defaults.render_scale, s.render_scale);
    CHECK(s.particles == skynet::ParticleLevel::High);
    CHECK(s.screen_brightness == ScreenBrightness::Max);
    CHECK(s.relief == skynet::ReliefLevel::Medium);
    CHECK_EQ(defaults.mouse_h, s.mouse_h);
    CHECK_EQ(defaults.pad_h, s.pad_h);
    CHECK_EQ(defaults.workers, s.workers);
    CHECK(s.reverse_stereo);
    CHECK_EQ(std::string("Kyle"), s.player_name);
    CHECK_EQ(1, static_cast<int>(s.mods.size()));
    if (!s.mods.empty()) {
        CHECK_EQ(std::string("ok"), s.mods[0]);
    }
    CHECK(s.net.classes == skynet::net::DmClassRules::Balanced);
    CHECK(!s.net.goal.has_value());
    CHECK_EQ(0, s.net.avatar);
    CHECK_EQ(NetMenuSettings::default_port, s.net.port);

    std::filesystem::remove(path);

    // surfaceRelief alone: on is MEDIUM.
    const std::string legacy = temp_path(".json");
    write_text(legacy,
               "{\"format\": \"skynet-cpp-settings\", \"version\": 1,"
               " \"surfaceRelief\": true}");
    CHECK(SettingsStore::load(legacy).relief ==
          skynet::ReliefLevel::Medium);
    std::filesystem::remove(legacy);

    // HUD ART: a file older than version 2 was saved with the DOS art by
    // default, so it gets the hi-res set once; a version 2 file's choice
    // stands.
    const std::string old_hud = temp_path(".json");
    write_text(old_hud,
               "{\"format\": \"skynet-cpp-settings\", \"version\": 1,"
               " \"hudArt\": \"LowRes\"}");
    CHECK(SettingsStore::load(old_hud).hud_art ==
          skynet::HudArtSet::HiRes);
    std::filesystem::remove(old_hud);
    const std::string new_hud = temp_path(".json");
    write_text(new_hud,
               "{\"format\": \"skynet-cpp-settings\", \"version\": 2,"
               " \"hudArt\": \"LowRes\"}");
    CHECK(SettingsStore::load(new_hud).hud_art ==
          skynet::HudArtSet::LowRes);
    std::filesystem::remove(new_hud);

    // HasDetail: a file with a DETAIL is not a first start; one without it,
    // and an absent file, is (AppHost.cs's first-start guess).
    {
        const std::string with_detail = temp_path(".json");
        write_text(with_detail,
                   "{\"format\": \"skynet-cpp-settings\", \"version\": 2,"
                   " \"detail\": \"High\"}");
        CHECK(SettingsStore::has_detail(with_detail));
        std::filesystem::remove(with_detail);

        const std::string no_detail = temp_path(".json");
        write_text(no_detail,
                   "{\"format\": \"skynet-cpp-settings\", \"version\": 2}");
        CHECK(!SettingsStore::has_detail(no_detail));
        std::filesystem::remove(no_detail);

        const std::string never_written = temp_path(".json");
        std::filesystem::remove(never_written);
        CHECK(!SettingsStore::has_detail(never_written));
    }

    // A file of someone else's is neither read nor overwritten.
    const std::string foreign = temp_path(".json");
    write_text(foreign, "{\"format\": \"someone-else\", \"detail\": \"Low\"}");
    const MenuSettings from_foreign = SettingsStore::load(foreign);
    CHECK(from_foreign.detail == defaults.detail);
    const MenuSettings settings;
    CHECK(SettingsStore::save(settings, foreign) == SaveResult::ForeignFile);
    {
        std::ifstream in(foreign, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
        CHECK(contains(text, "someone-else"));
    }
    std::filesystem::remove(foreign);

    // A broken file reads as the defaults.
    const std::string broken = temp_path(".json");
    write_text(broken, "{ not json");
    CHECK(SettingsStore::load(broken).sound_volume == defaults.sound_volume);
    std::filesystem::remove(broken);

    // Absent: defaults, and no foreign marker.
    const std::string absent = temp_path(".json");
    std::filesystem::remove(absent);
    CHECK(SettingsStore::is_own_or_absent(absent));
    CHECK(SettingsStore::load(absent).brightness == defaults.brightness);
}

void test_settings_look() {
    MenuSettings s;
    CHECK(near(s.lens().k1, 0.22f));
    CHECK(near(s.lens().k2, 0.24f));
    s.viewer = "custom";
    s.lens_k1 = 44;
    s.lens_k2 = 16;
    CHECK(near(s.lens().k1, 0.44f));
    CHECK(near(s.lens().k2, 0.16f));

    s.mouse_h = 6;
    CHECK(near(s.mouse_scale_x(), 0.5f));
    s.pad_dead_zone = 50;
    s.pad_h = 300;
    CHECK(near(static_cast<float>(s.pad_h) / 100.0f, 3.0f));

    s.sound_volume = 20;
    CHECK(near(s.sound_gain(), 1.0f));
    s.music_volume = -5;
    CHECK(near(s.music_gain(), 0.0f));
}


// The MODS screen's "carries" line: the catch-all carry bit (a mod that opens
// mounts) is not something the game reads.
void test_mods_carries_line() {
    using skynet::menu::ModsScreen;
    using skynet::mods::Carry;
    const auto bit = [](Carry kind) {
        return 1u << static_cast<unsigned>(kind);
    };

    retroeng::ModEntry mod;
    mod.carries = bit(Carry::Anything);
    CHECK_EQ(std::string("CARRIES NOTHING THE GAME READS"),
             ModsScreen::carries_line(mod));

    mod.carries |= bit(Carry::Textures) | bit(Carry::Tables);
    CHECK_EQ(std::string("CARRIES TEXTURES, TABLES"),
             ModsScreen::carries_line(mod));

    mod.kind = retroeng::ModKind::System;
    CHECK_EQ(std::string("SYSTEM"), ModsScreen::kind(mod));
}
}  // namespace

void test_menu_input() {
    using retroeng::Vec2;
    using retroeng::platform::Input;
    using retroeng::platform::MenuKey;
    using retroeng::platform::Pointer;
    using skynet::menu::MenuInput;

    Input input;
    input.press(MenuKey::Up);
    input.press(MenuKey::Accept);
    input.press(MenuKey::Back);
    input.press(MenuKey::Backspace);
    input.type("ab");
    const MenuInput frame =
        MenuInput::from(input, [](float x, float y) { return Vec2{x * 2, y * 2}; });
    CHECK(frame.up);
    CHECK(!frame.down);
    CHECK(!frame.left);
    CHECK(!frame.right);
    CHECK(frame.accept);
    CHECK(frame.back);
    CHECK(frame.erase);
    CHECK_EQ(frame.typed, std::string("ab"));
    CHECK_EQ(frame.control, std::string());
    CHECK_EQ(frame.pad_control, std::string());
    CHECK(!frame.pointer.has_value());
    CHECK(!frame.click);
    CHECK(near(frame.wheel, 0.0f));

    Input clicked;
    clicked.hold_pointer(Pointer::Left, Input::State::Down, Vec2{100.0f, 50.0f});
    const MenuInput frame2 =
        MenuInput::from(clicked, [](float x, float y) { return Vec2{x * 2, y * 2}; });
    CHECK(frame2.click);
    // Like the C#, From leaves the drag state to the caller (the app adds
    // input.is_held(Pointer::Left)).
    CHECK(!frame2.held);
    CHECK(frame2.pointer.has_value());
    CHECK(near(frame2.pointer->x, 200.0f));
    CHECK(near(frame2.pointer->y, 100.0f));
}

void test_list_scroll() {
    using retroeng::Vec2;
    using retroeng::render::Rect;
    using skynet::menu::ListScroll;
    using skynet::menu::MenuInput;

    ListScroll scroll(3, 20);
    const Rect track{100, 10, 8, 100};
    // 3 of 10 rows: 30 pixels of thumb, at the bottom when scrolled to the end.
    const Rect at_start = scroll.thumb(track, 0, 10);
    CHECK_EQ(at_start.x, 100);
    CHECK_EQ(at_start.y, 10);
    CHECK_EQ(at_start.height, 30);
    const Rect at_end = scroll.thumb(track, 7, 10);
    CHECK_EQ(at_end.y, 80);

    // A wheel notch (and a half one, kept) moves two rows a notch.
    const Rect body{0, 0, 100, 100};
    MenuInput wheel;
    wheel.wheel = 1.0f;
    int top = 5;
    CHECK(scroll.update(wheel, std::nullopt, top, 10, body, track));
    CHECK_EQ(top, 3);
    MenuInput half;
    half.wheel = 0.5f;
    CHECK(scroll.update(half, std::nullopt, top, 10, body, track));
    CHECK_EQ(top, 3);
    CHECK(scroll.update(half, std::nullopt, top, 10, body, track));
    CHECK_EQ(top, 1);

    // A click above the thumb pages back by visible - 1; below pages on.
    MenuInput click;
    click.click = true;
    click.held = true;
    top = 7;
    CHECK(scroll.update(click, Vec2{104.0f, 12.0f}, top, 10, body, track));
    CHECK_EQ(top, 5);
    click.click = false;
    click.held = false;
    click.click = true;
    click.held = true;
    CHECK(scroll.update(click, Vec2{104.0f, 100.0f}, top, 10, body, track));
    CHECK_EQ(top, 7);

    // A click on the thumb starts a drag: the thumb follows the pointer.
    ListScroll drag(3, 20);
    MenuInput grab;
    grab.click = true;
    grab.held = true;
    top = 0;
    CHECK(drag.update(grab, Vec2{104.0f, 12.0f}, top, 10, body, track));
    MenuInput held;
    held.held = true;
    CHECK(drag.update(held, Vec2{104.0f, 47.0f}, top, 10, body, track));
    // 35 pixels down the track's 70-pixel room is half of 7 rows (35 / 70 *
    // 7 = 3.5, rounded).
    CHECK_EQ(top, 4);
    CHECK(drag.update(held, Vec2{104.0f, 100.0f}, top, 10, body, track));
    CHECK_EQ(top, 7);

    // Letting go ends the drag; the wheel no longer moves it.
    MenuInput release;
    CHECK(!drag.update(release, std::nullopt, top, 10, body, track));
    CHECK_EQ(top, 7);

    // Rows dragged up: later rows come in.
    ListScroll rows(3, 20);
    MenuInput press;
    press.click = true;
    press.held = true;
    top = 2;
    CHECK(!rows.update(press, Vec2{50.0f, 60.0f}, top, 10, body, track));
    CHECK(rows.update(held, Vec2{50.0f, 20.0f}, top, 10, body, track));
    CHECK_EQ(top, 4);

    // A list that fits never scrolls.
    ListScroll short_list(5, 20);
    top = 0;
    CHECK(!short_list.update(wheel, std::nullopt, top, 5, body, track));
    CHECK_EQ(top, 0);
}

void test_view_styles() {
    using retroeng::render::AsciiColour;
    using retroeng::render::AsciiFont;
    using retroeng::render::AsciiTint;
    using retroeng::render::RenderStyle;
    using skynet::menu::ViewStyles;

    CHECK(ViewStyles::name(RenderStyle::Default) == "DEFAULT");
    CHECK(ViewStyles::name(RenderStyle::Ascii) == "RETRO ASCII");
    CHECK(ViewStyles::name(AsciiColour::Source) == "FULL COLOUR");
    CHECK(ViewStyles::name(AsciiColour::Green) == "GREEN");
    CHECK(ViewStyles::name(AsciiColour::Amber) == "AMBER");

    CHECK(ViewStyles::step(RenderStyle::Default, 1) == RenderStyle::Ascii);
    CHECK(ViewStyles::step(RenderStyle::Ascii, 1) == RenderStyle::Engraving);
    CHECK(ViewStyles::step(RenderStyle::Engraving, 1) == RenderStyle::Default);
    CHECK(ViewStyles::step(RenderStyle::Default, -1) == RenderStyle::Engraving);
    CHECK(ViewStyles::step(AsciiColour::Amber, 1) == AsciiColour::Source);
    CHECK(ViewStyles::step(AsciiColour::Source, -1) == AsciiColour::Amber);

    CHECK(ViewStyles::style_from("ASCII") == RenderStyle::Ascii);
    CHECK(!ViewStyles::style_from("pointcloud").has_value());
    CHECK(!ViewStyles::style_from("raytrace").has_value());
    CHECK(ViewStyles::colour_from("Green") == AsciiColour::Green);
    CHECK(!ViewStyles::colour_from("blue").has_value());
    CHECK_EQ(ViewStyles::words().size(), std::size_t{3});
    CHECK_EQ(ViewStyles::colour_words().size(), std::size_t{3});

    // POINT CLOUD is gone: the help names only the renderers left.
    const std::string help = ViewStyles::renderer_help;
    CHECK(help.find("point") == std::string::npos);
    CHECK(help.find("ASCII") != std::string::npos);
    CHECK(help.find("engraving") != std::string::npos);

    const auto ascii = ViewStyles::ascii(AsciiColour::Amber);
    CHECK(ascii.colour == AsciiColour::Amber);
    CHECK(ascii.font == AsciiFont::Small);
    CHECK_EQ(ascii.cell_width, 4);
    CHECK_EQ(ascii.cell_height, 6);
    CHECK_EQ(ascii.rows, 133);
    CHECK(near(ascii.backdrop, 1.0f));
    CHECK(ascii.ink_tint == AsciiTint::Pixel);
    CHECK(ascii.backdrop_tint == AsciiTint::Pixel);
    CHECK(near(ascii.black_level, 0.03f));
    CHECK(near(ascii.white_level, 0.4f));
    CHECK(near(ascii.gain, 1.2f));
    CHECK(!ascii.edges);
}

/// `renderer view`'s words: the engine's debug views, by name either way.
void test_view_modes() {
    using retroeng::render::ViewMode;
    using skynet::menu::ViewStyles;

    CHECK(ViewStyles::view_from("normal") == ViewMode::Normal);
    CHECK(ViewStyles::view_from("Wireframe") == ViewMode::Wireframe);
    CHECK(ViewStyles::view_from("UNLIT") == ViewMode::Unlit);
    CHECK(!ViewStyles::view_from("lit").has_value());
    for (const ViewMode mode :
         {ViewMode::Normal, ViewMode::Wireframe, ViewMode::Unlit}) {
        CHECK(ViewStyles::view_from(ViewStyles::view_word(mode)) == mode);
    }

    const std::string help = ViewStyles::renderer_help;
    CHECK(help.find("view") != std::string::npos);
    CHECK(help.find("not saved") != std::string::npos);
}

/// A first run's file: every action's keys and buttons, once.
void test_first_run_settings() {
    retroeng::platform::ActionSet actions;
    actions.add("FORWARD");
    const int jump = actions.add("JUMP");
    actions.add("FIRE");
    retroeng::platform::Input input(&actions);
    retroeng::platform::InputBindings bindings(input);
    CHECK(bindings.bind(jump, "Space"));

    const std::string path = temp_path(".json");
    std::filesystem::remove(path);
    CHECK(SettingsStore::create_if_missing(path, bindings));
    const MenuSettings made = SettingsStore::load(path);
    CHECK_EQ(made.bindings.size(), std::size_t{3});
    CHECK(made.bindings.at("JUMP") == std::vector<std::string>{"Space"});
    CHECK(made.command_binds.empty());
    CHECK(!SettingsStore::create_if_missing(path, bindings));
    std::filesystem::remove(path);
}

void test_menu_frame() {
    using retroeng::render::Rect;
    using retroeng::render::RectF;
    using skynet::menu::MenuFrame;

    // 1280 x 720: four screen pixels a DOS pixel across, 3.6 down; text at the
    // nearest whole scale, 4.
    const MenuFrame frame(1280, 720);
    CHECK(near(frame.scale_x, 4.0f));
    CHECK(near(frame.scale_y, 3.6f));
    CHECK_EQ(frame.text_scale(), 4);
    CHECK(near(frame.unit(), 0.5f));
    CHECK(near(frame.pixel(), 2.0f));
    CHECK(frame.canvas(0, 0, 320, 200) == (RectF{0.0f, 0.0f, 640.0f, 360.0f}));
    CHECK(frame.canvas(Rect{10, 20, 30, 40}) ==
          (RectF{10.0f * 4.0f * 0.5f, 20.0f * 3.6f * 0.5f,
                 30.0f * 4.0f * 0.5f, 40.0f * 3.6f * 0.5f}));
    CHECK(frame.window() == (RectF{0.0f, 0.0f, 640.0f, 360.0f}));

    // A canvas 640 wide at 720 pixels high is the 16:9 screen again.
    const MenuFrame same = MenuFrame::for_canvas(640.0f, 720);
    CHECK_EQ(same.width, 1280);
    CHECK_EQ(same.height, 720);
    CHECK(near(same.unit(), 0.5f));

    // A panel at the Godot port's factor 1 covers the DOS dialog centred.
    const Rect dos{0, 0, 320, 200};
    const MenuFrame panel = frame.panel(dos, 1.0f);
    CHECK(near(panel.scale_x, 1.0f));
    CHECK(near(panel.origin_x, 480.0f));
    CHECK(near(panel.origin_y, 260.0f));
    CHECK(near(panel.screen_x(0.0f), 480.0f));
    CHECK(near(panel.screen_y(0.0f), 260.0f));
    const retroeng::Vec2 at = panel.canvas_point(0.0f, 0.0f);
    CHECK(near(at.x, 240.0f));
    CHECK(near(at.y, 130.0f));
    const retroeng::Vec2 back = panel.to_dos(at);
    CHECK(near(back.x, 0.0f));
    CHECK(near(back.y, 0.0f));

    // Never past the window: factor 10 stops at the height's fit under the
    // title's menu bar (17 DOS pixels, 61 screen pixels here).
    const MenuFrame big = frame.panel(dos, 10.0f);
    CHECK(near(big.scale_x, 2.99f));
    CHECK(near(big.origin_x, 162.0f));
    CHECK(near(big.origin_y, 61.0f));

    // A dialog somewhere on the screen keeps its DOS position.
    const Rect dialog{100, 50, 120, 100};
    const MenuFrame placed = frame.panel(dialog, 1.0f);
    CHECK(near(placed.screen_x(100.0f),
               placed.origin_x + 100.0f * placed.scale_x));

    // A 1:1 window: one screen pixel a DOS pixel and a font pixel.
    const MenuFrame small(320, 200);
    CHECK_EQ(small.text_scale(), 1);
    CHECK(near(small.unit(), 1.8f));
    CHECK(near(small.pixel(), 1.8f));
}

void test_menu_layout() {
    using skynet::menu::LayoutPoint;
    using skynet::menu::LayoutSize;
    using skynet::menu::MenuLayout;
    using skynet::menu::MissionTab;

    // The bar's five buttons tile the 320-wide strip.
    CHECK_EQ(MenuLayout::bar_items.size(), std::size_t{5});
    CHECK_EQ(MenuLayout::bar_items[0].x, 0);
    CHECK_EQ(MenuLayout::bar_items[4].right(), 320);
    CHECK_EQ(MenuLayout::bar_items[2].right(), 197);
    CHECK_EQ(MenuLayout::bar_items[3].left(), 197);
    for (const retroeng::render::Rect& r : MenuLayout::bar_items) {
        CHECK_EQ(r.height, MenuLayout::bar_height);
    }

    // Panels centre on the DOS screen: NETGAME1 at (61, 34), as the DOS puts
    // its lit art over it.
    const LayoutPoint new_game = MenuLayout::centred(MenuLayout::new_game_size);
    CHECK_EQ(new_game.x, 61);
    CHECK_EQ(new_game.y, 34);
    CHECK(MenuLayout::at(new_game, MenuLayout::new_game_multi) ==
          (retroeng::render::Rect{76, 44, 169, 19}));
    CHECK_EQ(MenuLayout::new_game_lit_at.x, MenuLayout::new_game_multi.x);
    CHECK_EQ(MenuLayout::new_game_lit_at.y, MenuLayout::new_game_multi.y);

    // NAME.IMG sits a row lower than centred() puts it.
    const LayoutPoint name = MenuLayout::centred(MenuLayout::name_size);
    CHECK_EQ(name.x, 61);
    CHECK_EQ(name.y, 71);
    CHECK_EQ(MenuLayout::name_origin.y, 72);
    CHECK_EQ(MenuLayout::name_text_at[0].y, 21);
    CHECK_EQ(MenuLayout::name_field.y + 2, MenuLayout::name_text_at[0].y);

    // The network screen's item boxes: 11 apart, left and right columns.
    const retroeng::render::Rect left = MenuLayout::net_item(0, 0);
    CHECK(left == (retroeng::render::Rect{181, 74, 13, 8}));
    CHECK(MenuLayout::net_item(0, 5) ==
          (retroeng::render::Rect{181, 129, 13, 8}));
    CHECK_EQ(MenuLayout::net_item(1, 2).x, 282);
    CHECK_EQ(MenuLayout::net_item(1, 2).y, 96);
    CHECK_EQ(MenuLayout::net_items_left.size(), std::size_t{6});
    CHECK_EQ(MenuLayout::net_items_right.size(), std::size_t{6});

    // LOAD's ten slot bars: 12 high, from y 17, the last ending at 17 + 120.
    CHECK(MenuLayout::slot(0) == (retroeng::render::Rect{12, 17, 208, 12}));
    CHECK_EQ(MenuLayout::slot(9).y, 125);
    CHECK_EQ(MenuLayout::slot(9).bottom(), 137);
    CHECK_EQ(MenuLayout::slots, 10);

    // MOUSE's bars: 11 segments, 10 apart, the last one reaching the well.
    CHECK_EQ(MenuLayout::mouse_segment_y[0], 27);
    CHECK_EQ(MenuLayout::mouse_segment_y[0] + MenuLayout::mouse_segment_height,
             33);
    const int last = MenuLayout::mouse_segment_x +
                     MenuLayout::mouse_segment_pitch * 10 +
                     MenuLayout::mouse_segment_width + 1;
    CHECK_EQ(last, 182);
    CHECK(MenuLayout::mouse_horizontal.contains(last - 1, 27));
    CHECK(MenuLayout::mouse_segment_gap.right() <=
          MenuLayout::mouse_segment_x + MenuLayout::mouse_segment_pitch);

    // The CONTROLS boxes are the 17 slots, each with a C# action name.
    CHECK_EQ(MenuLayout::control_boxes.size(), std::size_t{17});
    CHECK_EQ(MenuLayout::control_boxes[0].box.y, 25);
    CHECK_EQ(MenuLayout::control_boxes[16].box.y, 128);
    CHECK(MenuLayout::default_control_action("forward") ==
          std::optional<std::string_view>("Forward"));
    CHECK(MenuLayout::default_control_action("up") ==
          std::optional<std::string_view>("Jump"));
    CHECK(MenuLayout::default_control_action("center_view") ==
          std::optional<std::string_view>("Center view"));
    CHECK(!MenuLayout::default_control_action("nonsense").has_value());
    for (const skynet::menu::ControlBox& box :
         MenuLayout::control_boxes) {
        CHECK(MenuLayout::default_control_action(box.slot).has_value());
    }

    // The mission tabs tile the top strip and name their art.
    CHECK_EQ(MenuLayout::brief_tabs.size(), std::size_t{4});
    CHECK(MenuLayout::brief_tabs[0].tab == MissionTab::Begin);
    CHECK(MenuLayout::brief_tabs[3].tab == MissionTab::Statistics);
    CHECK_EQ(MenuLayout::brief_tabs[3].rect.right(), 320);
    CHECK_EQ(MenuLayout::brief_tabs[1].grey, std::string_view("BUTTON06.IMG"));
    CHECK_EQ(MenuLayout::brief_tabs[1].green,
             std::string_view("BUTTON07.IMG"));
    CHECK_EQ(MenuLayout::brief_picture.bottom(), 150);
    CHECK_EQ(MenuLayout::brief_panel_rect.y, MenuLayout::brief_picture.bottom());

    // The panel scales are the Godot port's.
    CHECK(near(MenuLayout::new_game_scale, 4.0f));
    CHECK(near(MenuLayout::slots_scale, 3.0f));
    CHECK(near(MenuLayout::controls_scale, 4.0f));
    CHECK(near(MenuLayout::box_scale, 4.0f));
    CHECK_EQ(MenuLayout::tactical_palette, MenuLayout::brief_palette);
}

void test_title_art() {
    using retroeng::platform::SplashImage;
    using skynet::menu::TitleArt;

    // A 2 x 1 picture covered at 4 x 4: scaled up 4 times, its rows repeated.
    SplashImage art;
    art.width = 2;
    art.height = 1;
    art.rgba = {10, 0, 0, 255, 20, 0, 0, 255};
    const SplashImage covered = TitleArt::cover(art, 4, 4);
    CHECK_EQ(covered.width, 4);
    CHECK_EQ(covered.height, 4);
    CHECK(covered.valid());
    if (covered.valid()) {
        CHECK_EQ(10, static_cast<int>(covered.rgba[0]));
        CHECK_EQ(20, static_cast<int>(covered.rgba[3 * 4]));
        CHECK_EQ(10, static_cast<int>(covered.rgba[(3 * 4) * 4]));
    }

    // The veil darkens the bottom rows and leaves the top ones alone.
    SplashImage veil;
    veil.width = 1;
    veil.height = 10;
    veil.rgba.assign(40, 200);
    TitleArt::shade(veil, 0.5f, 0.35f);
    CHECK_EQ(200, static_cast<int>(veil.rgba[0]));
    const int last = static_cast<int>(veil.rgba[(9 * 4)]);
    CHECK(last < 200);
    CHECK(last >= 60);

    // Nothing to cover: an empty picture rather than a crash.
    CHECK(!TitleArt::cover(SplashImage{}, 4, 4).valid());
}

void test_detail_guess() {
    using skynet::Detail;
    using skynet::menu::DetailGuess;

    // Phones and software first, then old Intel, Intel discrete, integrated,
    // the small cards; anything else HIGH.
    CHECK(DetailGuess::pick("Adreno (TM) 740") == Detail::Low);
    CHECK(DetailGuess::pick("Mali-G78") == Detail::Low);
    CHECK(DetailGuess::pick("llvmpipe (LLVM 17.0, 256 bits)") == Detail::Low);
    CHECK(DetailGuess::pick("Intel(R) HD Graphics 620") == Detail::Low);
    CHECK(DetailGuess::pick("Intel(R) Arc(TM) A770 Graphics") == Detail::High);
    CHECK(DetailGuess::pick("Intel(R) UHD Graphics 630") == Detail::Medium);
    CHECK(DetailGuess::pick("AMD Radeon(TM) Graphics") == Detail::Medium);
    CHECK(DetailGuess::pick("AMD Radeon RX 6500 XT") == Detail::Medium);
    CHECK(DetailGuess::pick("NVIDIA GeForce GTX 1650") == Detail::Medium);
    CHECK(DetailGuess::pick("NVIDIA GeForce RTX 4070") == Detail::High);
    CHECK(DetailGuess::pick("") == Detail::High);
}


/// MenuActions for a screen test: nothing is started, nothing is saved.
class SilentActions final : public skynet::menu::MenuActions {
public:
    void start_game(skynet::formats::GameKind, int,
                    const skynet::campaign::Pilot&) override {}
    void begin_mission() override {}
    void resume() override {}
    void restart_mission() override {}
    void quit_to_title() override {}
    void quit() override {}
    void load_game(int) override {}
    bool save_game(int) override { return false; }
    void settings_changed(const MenuSettings& settings) override {
        last = settings;
    }
    void sound(std::string_view) override {}

    MenuSettings last;
};

/// MOUSE's bars reach below DOS's slowest divisor 11 (#85): the first segment
/// splits into slower steps, DOS's own keep their divisors.
void test_mouse_slow_steps() {
    using skynet::menu::MenuSystem;
    using skynet::menu::MouseScreen;
    constexpr int dos_steps = 11;
    constexpr int slowest = 72;

    for (int lit = 1; lit <= dos_steps; ++lit) {
        CHECK_EQ(dos_steps + 1 - lit, MenuSettings::mouse_value(lit));
        CHECK_EQ(lit, MenuSettings::mouse_lit(dos_steps + 1 - lit));
    }

    MenuSettings settings;
    SilentActions actions;
    MenuSystem menu(actions, settings);
    menu.push(new MouseScreen());
    auto* bar = menu.current()->find("horizontal");
    CHECK(bar != nullptr);
    if (bar == nullptr) {
        return;
    }

    // Left goes on slower past divisor 11, ends at the slowest and comes back.
    settings.mouse_h = dos_steps;
    int steps = 0;
    for (int last = 0; last != settings.mouse_h && steps < 100; ++steps) {
        last = settings.mouse_h;
        bar->adjust(-1);
        CHECK(settings.mouse_h >= last);
    }
    CHECK_EQ(slowest, settings.mouse_h);
    CHECK(near(3.0f / 72.0f, settings.mouse_scale_x()));
    for (; steps > 1; --steps) {
        bar->adjust(1);
    }
    CHECK_EQ(dos_steps, settings.mouse_h);

    // Accept wraps from the fastest to the slowest.
    settings.mouse_h = 1;
    bar->activate();
    CHECK_EQ(slowest, settings.mouse_h);

    // A click: the well's left end is the slowest, the first segment's right
    // end DOS's slowest.
    bar->click_at(0.0f);
    CHECK_EQ(slowest, settings.mouse_h);
    bar->click_at(8.5f / 112.0f);
    CHECK_EQ(dos_steps, settings.mouse_h);
    bar->click_at(1.0f);
    CHECK_EQ(1, settings.mouse_h);

    // Stored; a divisor between two steps is kept.
    const std::string path = temp_path(".json");
    settings.mouse_h = slowest;
    settings.mouse_v = 20;
    CHECK(SettingsStore::save(settings, path) == SaveResult::Saved);
    const MenuSettings loaded = SettingsStore::load(path);
    std::filesystem::remove(path);
    CHECK_EQ(slowest, loaded.mouse_h);
    CHECK_EQ(20, loaded.mouse_v);
}

/// GAMEPLAY (C# 0.45): DETAIL opens it in place of DOS's RESOLUTION pair, its
/// ROBOT AI row flips the setting and says what each value means.
void test_gameplay_screen() {
    using skynet::enemies::RobotAi;
    using skynet::menu::DetailScreen;
    using skynet::menu::GameplayScreen;
    using skynet::menu::MenuSystem;

    MenuSettings settings;
    SilentActions actions;
    MenuSystem menu(actions, settings);

    menu.push(new DetailScreen());
    auto* detail = menu.current();
    CHECK(detail != nullptr);
    if (detail == nullptr) {
        return;
    }

    // GAMEPLAY sits where DOS's 320 / 640 pair was: it is there, they are not.
    bool gameplay = false;
    bool resolution = false;
    for (const auto& item : detail->items()) {
        gameplay = gameplay || item.id() == "gameplay";
        resolution = resolution || item.id() == "res320" ||
                     item.id() == "res640";
    }
    CHECK(gameplay);
    CHECK(!resolution);

    // DETAIL's GAMEPLAY opens the screen.
    for (auto& item : detail->items()) {
        if (item.id() == "gameplay") {
            CHECK(item.activate != nullptr);
            if (item.activate) {
                item.activate();
            }
        }
    }
    auto* screen = dynamic_cast<GameplayScreen*>(menu.current());
    CHECK(screen != nullptr);
    if (screen == nullptr) {
        return;
    }
    CHECK(screen->name() == "gameplay");

    // The row reads the setting, and the hint says what it means.
    CHECK(settings.robot_ai == RobotAi::Improved);
    CHECK(screen->value("robotai") == "IMPROVED");
    CHECK(screen->hint_of("robotai") == "ROBOTS MOVE AND AIM SMARTER");
    CHECK(screen->value("nonsense").empty());
    CHECK(screen->hint_of("exit").empty());

    // Every kind of step flips it, and each flip is applied at once.
    auto& items = screen->items();
    CHECK(items.size() >= 2);
    if (items.size() >= 2) {
        CHECK(items[0].id() == "robotai");
        CHECK(items.back().id() == "exit");

        if (items[0].activate) {
            items[0].activate();
        }
        CHECK(settings.robot_ai == RobotAi::Classic);
        CHECK(screen->value("robotai") == "CLASSIC");
        CHECK(screen->hint_of("robotai") == "ROBOTS AS IN DOS");

        if (items[0].adjust) {
            items[0].adjust(1);
        }
        CHECK(settings.robot_ai == RobotAi::Improved);

        // FULL PICKUPS (issue #25): TAKE, DOS's, until a step flips it.
        CHECK(items.size() >= 3);
        CHECK(items[1].id() == "fullpickups");
        CHECK(screen->value("fullpickups") == "TAKE");
        CHECK(screen->hint_of("fullpickups").find("DOS") != std::string::npos);
        if (items[1].activate) {
            items[1].activate();
        }
        CHECK(settings.full_pickups ==
              skynet::campaign::FullPickups::Leave);
        CHECK(screen->value("fullpickups") == "LEAVE");

        // EXIT pops back to DETAIL.
        if (items.back().activate) {
            items.back().activate();
        }
        CHECK(menu.current() == detail);
    }
}

/// OPTIONS -> DETAIL -> GAMEPLAY: MUSIC (ORIGINAL / SOUNDFONT) and SOUNDFONT
/// (which .sf2), issue #70 (C# MusicMenuTests).
struct MusicMenu {
    MenuSettings settings;
    SilentActions actions;
    std::string path = temp_path(".json");
    std::unique_ptr<skynet::menu::MenuSystem> menu;
    skynet::menu::GameplayScreen* screen = nullptr;

    explicit MusicMenu(std::vector<std::string> fonts) {
        using skynet::menu::MenuContext;
        MenuContext context;
        context.sound_fonts = [fonts] { return fonts; };
        menu = std::make_unique<skynet::menu::MenuSystem>(
            actions, settings, std::move(context), path);
        menu->push(new skynet::menu::GameplayScreen());
        screen = dynamic_cast<skynet::menu::GameplayScreen*>(
            menu->current());
    }
    ~MusicMenu() { std::filesystem::remove(path); }

    skynet::menu::MenuItem* item(std::string_view id) {
        for (auto& i : screen->items()) {
            if (i.id() == id) {
                return &i;
            }
        }
        return nullptr;
    }
};

void test_music_settings() {
    using skynet::audio::MusicSynth;
    CHECK(MenuSettings().music_synth == MusicSynth::Original);
    CHECK(MenuSettings().sound_font.empty());

    const std::string path = temp_path(".json");
    MenuSettings saved;
    saved.music_synth = MusicSynth::SoundFont;
    saved.sound_font = "GeneralUser-GS.sf2";
    CHECK(SettingsStore::save(saved, path) == SaveResult::Saved);
    const MenuSettings loaded = SettingsStore::load(path);
    CHECK(loaded.music_synth == MusicSynth::SoundFont);
    CHECK(loaded.sound_font == "GeneralUser-GS.sf2");

    // A bad id loads empty; an old mod id loads as its file name.
    for (const char* bad : {"x/../a.sf2", "a/b/c.sf2", "a/b.txt"}) {
        saved.sound_font = bad;
        CHECK(SettingsStore::save(saved, path) == SaveResult::Saved);
        CHECK(SettingsStore::load(path).sound_font.empty());
    }
    saved.sound_font = "skynet-soundfont/Roland.SC-55.sf2";
    CHECK(SettingsStore::save(saved, path) == SaveResult::Saved);
    CHECK(SettingsStore::load(path).sound_font == "Roland.SC-55.sf2");
    std::filesystem::remove(path);
}

void test_music_rows_without_sf2() {
    using skynet::audio::MusicSynth;
    MusicMenu m({});
    CHECK(m.screen != nullptr);
    if (m.screen == nullptr) {
        return;
    }
    CHECK(m.screen->value("music") == "ORIGINAL");
    CHECK(m.screen->hint_of("music").find("SOUNDFONTS") != std::string::npos);

    // Accept and right do not reach SOUNDFONT; the SOUNDFONT row says NONE.
    auto* music = m.item("music");
    CHECK(music != nullptr);
    if (music != nullptr) {
        music->activate();
        music->adjust(1);
    }
    CHECK(m.settings.music_synth == MusicSynth::Original);
    CHECK(m.actions.last.music_synth == MusicSynth::Original);
    CHECK(m.screen->value("soundfont") == "NONE");
}

void test_music_rows_pick_and_step() {
    using skynet::audio::MusicSynth;
    MusicMenu m({"First.sf2", "Second.sf2"});
    CHECK(m.screen != nullptr);
    auto* music = m.screen != nullptr ? m.item("music") : nullptr;
    auto* font = m.screen != nullptr ? m.item("soundfont") : nullptr;
    CHECK((music != nullptr && font != nullptr));
    if (music == nullptr || font == nullptr) {
        return;
    }

    // Accept: ORIGINAL -> SOUNDFONT with the first .sf2, applied and saved
    // at once.
    music->activate();
    CHECK(m.actions.last.music_synth == MusicSynth::SoundFont);
    CHECK(m.actions.last.sound_font == "First.sf2");
    CHECK(SettingsStore::load(m.path).music_synth == MusicSynth::SoundFont);
    CHECK(m.screen->value("music") == "SOUNDFONT");

    // SOUNDFONT row: right steps to the next file, wrapping.
    CHECK(m.screen->value("soundfont") == "FIRST");
    font->adjust(1);
    CHECK(m.settings.sound_font == "Second.sf2");
    CHECK(m.screen->value("soundfont") == "SECOND");
    font->adjust(1);
    CHECK(m.settings.sound_font == "First.sf2");
}

TEST_SUITE("menu") {

TEST_CASE("menu: test pilot") {
    test_pilot();
}

TEST_CASE("menu: test mods carries line") {
    test_mods_carries_line();
}

TEST_CASE("menu: test dm protocol") {
    test_dm_protocol();
}

TEST_CASE("menu: test avatar table") {
    test_avatar_table();
}

TEST_CASE("menu: test master addresses") {
    test_master_addresses();
}

TEST_CASE("menu: test settings defaults") {
    test_settings_defaults();
}

TEST_CASE("menu: test settings round trip") {
    test_settings_round_trip();
}

TEST_CASE("menu: test settings full pickups") {
    test_settings_full_pickups();
}

TEST_CASE("menu: test settings load rules") {
    test_settings_load_rules();
}

TEST_CASE("menu: test settings look") {
    test_settings_look();
}

TEST_CASE("menu: test menu input") {
    test_menu_input();
}

TEST_CASE("menu: test list scroll") {
    test_list_scroll();
}

TEST_CASE("menu: test view styles") {
    test_view_styles();
}

TEST_CASE("menu: test view modes") {
    test_view_modes();
}

TEST_CASE("menu: test menu frame") {
    test_menu_frame();
}

TEST_CASE("menu: test title art") {
    test_title_art();
}

TEST_CASE("menu: test detail guess") {
    test_detail_guess();
}

TEST_CASE("menu: test mouse slow steps") {
    test_mouse_slow_steps();
}

TEST_CASE("menu: test gameplay screen") {
    test_gameplay_screen();
}

TEST_CASE("menu: test music settings") {
    test_music_settings();
}

TEST_CASE("menu: test music rows without sf2") {
    test_music_rows_without_sf2();
}

TEST_CASE("menu: test music rows pick and step") {
    test_music_rows_pick_and_step();
}

TEST_CASE("menu: test menu layout") {
    test_menu_layout();
}

TEST_CASE("menu: test first run settings") {
    test_first_run_settings();
}

TEST_CASE("menu: vsync row shows the modes the display runs") {
    using skynet::menu::DisplayOptions;
    using retroeng::render::VSync;
    // Android's Vulkan: FIFO only. OFF runs as ON; the row stays ON.
    const std::vector<VSync> fifo{VSync::On};
    CHECK(DisplayOptions::in_effect(VSync::Off, fifo) == VSync::On);
    CHECK(DisplayOptions::step_vsync(VSync::On, 1, fifo) == VSync::On);
    CHECK(DisplayOptions::step_vsync(VSync::Off, -1, fifo) == VSync::On);
    // FIFO and MAILBOX: OFF runs as ADAPTIVE; the row steps ON <-> ADAPTIVE.
    const std::vector<VSync> mailbox{VSync::On, VSync::Adaptive};
    CHECK(DisplayOptions::in_effect(VSync::Off, mailbox) == VSync::Adaptive);
    CHECK(DisplayOptions::step_vsync(VSync::On, 1, mailbox) == VSync::Adaptive);
    CHECK(DisplayOptions::step_vsync(VSync::Adaptive, 1, mailbox) == VSync::On);
    // All three: OFF, ON, ADAPTIVE as before.
    const std::vector<VSync> all{VSync::Off, VSync::On, VSync::Adaptive};
    CHECK(DisplayOptions::step_vsync(VSync::Off, 1, all) == VSync::On);
    CHECK(DisplayOptions::step_vsync(VSync::Off, -1, all) == VSync::Adaptive);
}

}  // TEST_SUITE

}  // namespace skynet_tests
