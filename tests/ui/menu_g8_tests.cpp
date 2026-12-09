// Port of the C# 1.2-1.6 menu and HUD tests of package G8a
// (SkyNet.Game.Tests/Menu/{MenuTests,DisplayTests,NetMenuTests,
// TacticalTests,ShockLoadingArtTests}.cs, Hud/HudTests.cs): DISPLAY's
// CROSSHAIR, the settings' new keys, the title LOAD's game tabs, the network
// screens' on-screen keyboard, the briefing's mission numbers and TACTICAL's
// scrolling, Future Shock's loading art, UNKNOWN GAME DATA's IGNORE, the
// satchel countdown.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/cache_migration.h"

#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/img_file.h"
#include "formats/palette.h"
#include "gameplay/hud/crosshair_style.h"
#include "gameplay/hud/hud_state.h"
#include "ui/menu/data_notice.h"
#include "ui/menu/display_screen.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_layout.h"
#include "settings/menu_settings.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/mission_screen.h"
#include "ui/menu/net_screens.h"
#include "ui/menu/screens.h"
#include "ui/menu/tactical_preview.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using skynet::formats::GameKind;
using skynet::hud::CrosshairStyle;
using skynet::hud::Crosshairs;
using skynet::hud::HudFormat;
using skynet::menu::DisplayScreen;
using skynet::menu::MenuActions;
using skynet::menu::KeyboardKind;
using skynet::menu::MenuContext;
using skynet::menu::MenuFrame;
using skynet::menu::MenuInput;
using skynet::menu::MenuLayout;
using skynet::settings::MenuSettings;
using skynet::menu::MenuSystem;
using skynet::menu::MissionBriefing;
using skynet::menu::MissionScreen;
using skynet::settings::SaveResult;
using skynet::settings::SettingsStore;

const MenuFrame frame(1280, 800);

MenuInput accept_input() {
    MenuInput input;
    input.accept = true;
    return input;
}

MenuInput back_input() {
    MenuInput input;
    input.back = true;
    return input;
}

// The menus' wishes as lines ("load 3"), the settings applied counted.
class Recorder final : public MenuActions {
public:
    void start_game(GameKind, int,
                    const skynet::campaign::Pilot&) override {}
    void begin_mission() override {}
    void resume() override {}
    void restart_mission() override {}
    void quit_to_title() override {}
    void quit() override {}
    void load_game(int slot) override {
        calls.push_back("load " + std::to_string(slot));
    }
    bool save_game(int) override { return false; }
    void settings_changed(const MenuSettings&) override { ++applied; }
    void sound(std::string_view) override {}

    std::vector<std::string> calls;
    int applied = 0;
};

// A folder for this file's settings, removed at the end.
std::filesystem::path scratch() {
    std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "skynet_menu_g8_tests";
    std::filesystem::create_directories(dir);
    return dir;
}

void test_crosshair_row() {
    Recorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings);
    menu.open_title();
    menu.push(new DisplayScreen());
    auto* screen = dynamic_cast<DisplayScreen*>(menu.current());
    CHECK(screen != nullptr);
    if (screen == nullptr) {
        return;
    }

    const std::vector<std::string> expected{"CURRENT", "DOS", "DOT", "CROSS",
                                            "CURRENT"};
    CHECK_EQ(expected[0], screen->value("crosshair"));
    MenuInput right;
    right.right = true;
    for (std::size_t i = 1; i < expected.size(); ++i) {
        screen->select("crosshair");
        menu.update(right, frame);
        CHECK_EQ(expected[i], screen->value("crosshair"));
    }
    CHECK(settings.crosshair == CrosshairStyle::Current);
    CHECK_EQ(4, log.applied);
    CHECK(Crosshairs::step(CrosshairStyle::Current, -1) ==
          CrosshairStyle::Cross);

    // Fourteen rows: the buttons under them.
    CHECK_EQ(std::size_t{14}, DisplayScreen::rows.size());
    CHECK_EQ(198, DisplayScreen::button_top);
}

void test_settings_keys() {
    const std::filesystem::path dir = scratch();
    const std::string path = (dir / "g8.json").string();
    CHECK(MenuSettings{}.crosshair == CrosshairStyle::Current);
    for (CrosshairStyle style :
         {CrosshairStyle::Current, CrosshairStyle::Dos, CrosshairStyle::Dot,
          CrosshairStyle::Cross}) {
        MenuSettings s;
        s.crosshair = style;
        s.ignored_data = "skynet:0123456789abcdef";
        CHECK(SettingsStore::save(s, path) == SaveResult::Saved);
        const MenuSettings back = SettingsStore::load(path);
        CHECK(back.crosshair == style);
        CHECK_EQ(std::string("skynet:0123456789abcdef"), back.ignored_data);
    }
    CHECK(SettingsStore::serialize(MenuSettings{}).find("\"ignoredData\"") !=
          std::string::npos);

    // Phones start without shadows (they multiply the draw calls by 2.5).
    using retroeng::platform::Os;
    CHECK(MenuSettings::default_shadows(Os::Android) ==
          skynet::settings::ShadowQuality::Off);
    CHECK(MenuSettings::default_shadows(Os::Windows) ==
          skynet::settings::ShadowQuality::High);
    std::filesystem::remove_all(dir);
}

// abb90cb1: the app-data history goes straight into cache/.
void test_copy_from_app_data() {
    const std::filesystem::path dir = scratch() / "copy";
    const std::filesystem::path from = dir / "from";
    const std::filesystem::path to = dir / "to";
    std::filesystem::create_directories(from / "saves");
    std::ofstream(from / SettingsStore::file_name) << "{}";
    std::ofstream(from / "console-history.txt") << "god\n";
    std::ofstream(from / "saves" / "slot0.sav") << "x";

    CHECK_EQ(3, SettingsStore::copy_from_app_data(from.string(), to.string()));
    CHECK(std::filesystem::exists(to / SettingsStore::file_name));
    CHECK(std::filesystem::exists(to / retroeng::CacheRoot::name /
                                  "console-history.txt"));
    CHECK(!std::filesystem::exists(to / "console-history.txt"));
    CHECK(std::filesystem::exists(to / "saves" / "slot0.sav"));

    // Again: nothing new to copy.
    CHECK_EQ(0, SettingsStore::copy_from_app_data(from.string(), to.string()));
    std::filesystem::remove_all(scratch());
}

// #69: SkyNET and Future Shock both saved in slot 3; the title's LOAD
// reaches each (Future Shock's slots follow SkyNET's: 13 = its slot 3).
void test_title_load_tabs() {
    Recorder log;
    MenuSettings settings;
    MenuContext context;
    context.future_shock_available = true;
    context.slot_name = [](int i) -> std::optional<std::string> {
        if (i == 3 || i == 13) {
            return "SAVE " + std::to_string(i);
        }
        return std::nullopt;
    };
    MenuSystem menu(log, settings, context);
    menu.open_title();
    menu.current()->select("load");
    menu.update(accept_input(), frame);
    CHECK((menu.current()->highlighted() != nullptr &&
           menu.current()->highlighted()->id() == "slot3"));
    menu.update(accept_input(), frame);
    CHECK((log.calls == std::vector<std::string>{"load 3"}));

    menu.open_title();
    menu.current()->select("load");
    menu.update(accept_input(), frame);
    menu.current()->select("shock");
    menu.update(accept_input(), frame);
    CHECK((menu.current()->find("slot3") != nullptr &&
           menu.current()->find("slot3")->enabled));
    CHECK((menu.current()->find("slot0") != nullptr &&
           !menu.current()->find("slot0")->enabled));
    menu.current()->select("slot3");
    menu.update(accept_input(), frame);
    CHECK((log.calls == std::vector<std::string>{"load 3", "load 13"}));

    // In game LOAD lists the running game's slots alone: no game tabs.
    menu.open_pause();
    menu.current()->select("load");
    menu.update(accept_input(), frame);
    CHECK(menu.current()->find("shock") == nullptr);
}

// No Future Shock data beside SkyNET's: NEW GAME's FUTURE SHOCK shows DOS's
// POPUPFS1.IMG; its OK (or Esc) goes back to NEW GAME. With the data it
// starts.
void test_future_shock_needs_its_data() {
    for (const bool available : {false, true}) {
        Recorder log;
        MenuSettings settings;
        MenuContext context;
        context.future_shock_available = available;
        MenuSystem menu(log, settings, context);
        menu.open_title();
        menu.current()->select("new");
        menu.update(accept_input(), frame);
        menu.current()->select("futureshock");
        menu.update(accept_input(), frame);
        CHECK(!menu.toast().has_value());
        if (available) {
            CHECK(menu.current()->name() == "pilot");
            continue;
        }

        const auto* box =
            dynamic_cast<const skynet::menu::PanelScreen*>(menu.current());
        CHECK(menu.current()->name() == "fsmissing");
        CHECK((box != nullptr &&
               box->image_name() == MenuLayout::future_shock_missing));
        CHECK(menu.current()->find("ok") != nullptr);
        menu.update(accept_input(), frame);
        CHECK(menu.current()->name() == "newgame");

        menu.current()->select("futureshock");
        menu.update(accept_input(), frame);
        menu.update(back_input(), frame);
        CHECK(menu.current()->name() == "newgame");
    }
}

MenuContext net_context(KeyboardKind keyboard) {
    MenuContext context;
    context.keyboard = keyboard;
    context.lan_browser = [] {
        return std::unique_ptr<retroeng::net::DiscoveryBrowser>();
    };
    return context;
}

void to_multiplayer(MenuSystem& menu) {
    menu.open_title();
    menu.update(accept_input(), frame);
    menu.current()->select("multi");
    menu.update(accept_input(), frame);
    CHECK(dynamic_cast<skynet::menu::MultiplayerScreen*>(
              menu.current()) != nullptr);
}

// A tap at a DOS pixel of the open screen.
MenuInput tap_at(MenuSystem& menu, float x, float y) {
    MenuInput input;
    input.pointer = menu.current()->frame_in(frame).canvas_point(x, y);
    input.click = true;
    return input;
}

MenuInput tap(MenuSystem& menu, std::string_view id) {
    const retroeng::Vec2 c = menu.current()->find(id)->centre();
    return tap_at(menu, c.x, c.y);
}

// MULTI-PLAYER's lit buttons sit on its panel: NETJOIN2.CFA at DOS (65, 47),
// the panel's (50, 38) plus (15, 9), not at the screen's corner.
void test_multiplayer_lit_on_panel() {
    Recorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, net_context(KeyboardKind::Physical));
    to_multiplayer(menu);
    for (const skynet::menu::MenuItem& item : menu.current()->items()) {
        CHECK(item.lit.has_value());
        if (!item.lit) {
            continue;
        }
        CHECK_EQ(65, item.lit->at.x);
        CHECK_EQ(47, item.lit->at.y);
    }
}

void test_host_takes_text_only_on_a_box() {
    Recorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, net_context(KeyboardKind::Physical));
    to_multiplayer(menu);
    menu.update(accept_input(), frame);
    auto* host =
        dynamic_cast<skynet::menu::NetHostScreen*>(menu.current());
    CHECK(host != nullptr);
    if (host == nullptr) {
        return;
    }
    CHECK(!menu.takes_text());  // START
    const std::vector<std::pair<std::string, bool>> boxes{
        {"exit", false}, {"skill", false},   {"cheats", false},
        {"name", true},  {"bots", true},     {"password", true}};
    for (const auto& [id, text] : boxes) {
        host->select(id);
        CHECK_EQ(text, menu.takes_text());
    }

    // A tap on a box takes text; a tap off every item lets it go.
    menu.update(tap(menu, "name"), frame);
    CHECK(menu.takes_text());
    menu.update(tap_at(menu, 1.0f, 1.0f), frame);
    CHECK(!menu.takes_text());
    CHECK(menu.current() == host);
}

void test_touch_screen_keyboard() {
    Recorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, net_context(KeyboardKind::OnScreen));
    to_multiplayer(menu);
    menu.update(accept_input(), frame);
    CHECK(dynamic_cast<skynet::menu::NetHostScreen*>(menu.current()) !=
          nullptr);
    CHECK(!menu.takes_text());
    menu.update(back_input(), frame);
    menu.current()->select("join");
    menu.update(accept_input(), frame);
    auto* join =
        dynamic_cast<skynet::menu::NetJoinScreen*>(menu.current());
    CHECK(join != nullptr);
    if (join == nullptr) {
        return;
    }
    CHECK(!menu.takes_text());

    // A tap on a box opens the keyboard; Back closes it and stays, a second
    // Back leaves.
    menu.update(tap(menu, "name"), frame);
    CHECK(menu.takes_text());
    menu.update(back_input(), frame);
    CHECK(!menu.takes_text());
    CHECK(menu.current() == join);

    // Enter (the keyboard's Done) closes it too.
    menu.update(tap(menu, "password"), frame);
    MenuInput typed;
    typed.typed = "x";
    menu.update(typed, frame);
    CHECK(menu.takes_text());
    menu.update(accept_input(), frame);
    CHECK(!menu.takes_text());
    CHECK(menu.current() == join);
    menu.update(back_input(), frame);
    CHECK(dynamic_cast<skynet::menu::MultiplayerScreen*>(
              menu.current()) != nullptr);

    // A keyboard opens the join screen typing; Esc leaves.
    Recorder keys_log;
    MenuSystem keys(keys_log, settings, net_context(KeyboardKind::Physical));
    to_multiplayer(keys);
    keys.current()->select("join");
    keys.update(accept_input(), frame);
    CHECK((keys.current()->highlighted() != nullptr &&
           keys.current()->highlighted()->id() == "address"));
    CHECK(keys.takes_text());
    keys.update(back_input(), frame);
    CHECK(dynamic_cast<skynet::menu::MultiplayerScreen*>(
              keys.current()) != nullptr);
}

// #39: the header counts the campaign's missions as DOS's stats screen
// does; #29: up / down scroll TACTICAL's text, the wheel changes the unit.
void test_mission_screen() {
    MissionBriefing fs;
    fs.game = GameKind::FutureShock;
    fs.mission = 7;
    fs.map = 70;
    CHECK_EQ(std::string("MISSION 6"),
             MissionScreen::build_pages(fs)[0].title);

    const std::string text = "[TA]\ntachkftr\ntac600ps\n%%%%\n";
    MissionBriefing m;
    m.game = GameKind::SkyNet;
    m.mission = 1;
    m.map = 210;
    m.briefing = skynet::formats::Briefing::parse(skynet::formats::ByteSpan{
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    Recorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings);
    MissionScreen& screen = menu.open_mission(m);
    screen.open(skynet::menu::MissionTab::Tactical);
    if (screen.dossiers().size() < 2) {
        return;
    }
    MenuInput down;
    down.down = true;
    menu.update(down, frame);
    CHECK_EQ(0, screen.dossier());
    MenuInput wheel;
    wheel.wheel = -1.0f;
    menu.update(wheel, frame);
    CHECK_EQ(1, screen.dossier());
}

// UNKNOWN GAME DATA comes up once a run, never for data IGNOREd before.
void test_data_notice_offer() {
    skynet::storage::DataCheck check;
    check.game = GameKind::SkyNet;
    check.differs = {"MDMDMAP2.BSA"};
    const std::vector<skynet::storage::DataCheck> unknown{check};

    Recorder log;
    MenuSettings settings;
    MenuContext context;
    context.unknown_data = unknown;
    MenuSystem menu(log, settings, context);
    menu.open_title();
    CHECK(dynamic_cast<skynet::menu::DataNotice*>(menu.current()) !=
          nullptr);
    menu.current()->select("ignore");
    menu.update(accept_input(), frame);
    CHECK_EQ(skynet::menu::DataNotice::key(unknown),
             settings.ignored_data);
    menu.open_title();
    CHECK(dynamic_cast<skynet::menu::DataNotice*>(menu.current()) ==
          nullptr);

    MenuSystem again(log, settings, context);
    again.open_title();
    CHECK(dynamic_cast<skynet::menu::DataNotice*>(again.current()) ==
          nullptr);
}

void test_countdown() {
    // DOS v1.01 0x138102 / 0x1381a2: p4 (15) less the rounded seconds gone,
    // two digits.
    CHECK(!HudFormat::countdown(-1.0f).has_value());
    CHECK_EQ(std::string("Detonation in:15 secs."),
             HudFormat::countdown(15.0f).value_or(""));
    CHECK_EQ(std::string("Detonation in:15 secs."),
             HudFormat::countdown(14.6f).value_or(""));
    CHECK_EQ(std::string("Detonation in:14 secs."),
             HudFormat::countdown(14.4f).value_or(""));
    CHECK_EQ(std::string("Detonation in:09 secs."),
             HudFormat::countdown(9.2f).value_or(""));
    CHECK_EQ(std::string("Detonation in:00 secs."),
             HudFormat::countdown(0.2f).value_or(""));
    CHECK(skynet::hud::HudState::empty().countdown < 0.0f);
}

// The patches cover each button with the strip just below it.
void test_shock_loading_layout() {
    for (std::size_t i = 0; i < MenuLayout::shock_loading_patches.size(); ++i) {
        const auto& patch = MenuLayout::shock_loading_patches[i];
        const auto& button = MenuLayout::shock_loading_buttons[i];
        CHECK(patch.target == button);
        CHECK_EQ(button.y + button.height, patch.source.y);
        CHECK_EQ(button.x, patch.source.x);
        CHECK_EQ(button.width, patch.source.width);
        CHECK_EQ(button.height, patch.source.height);
    }
    CHECK_EQ(std::string("SKYNET.COL"), std::string(MenuLayout::menu_palette));
}

// Unused .COL slots are filler magenta (239, 51, 239 and its ramp).
bool magenta(const skynet::formats::Palette& p, int i) {
    return p.r(i) > 100 && p.b(i) > 100 && p.g(i) < p.r(i) / 2;
}

// #33: the menus' palette has no magenta under SAVE.IMG; the dossier model's
// palette is BRIEF.COL.
void test_palettes_with_data(const std::string& dir) {
    const auto data = skynet::formats::GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }
    CHECK(skynet::menu::TacticalPreview::model_palette(*data)
              .has_value());

    const auto [path, variant] = data->front_archive("MDMDIMGS.BSA");
    const auto images = skynet::formats::BsaArchive::open(path, variant);
    CHECK(images != nullptr);
    if (!images) {
        return;
    }
    const auto pal_bytes =
        images->read(std::string(MenuLayout::menu_palette));
    const auto save_bytes = images->read(std::string(MenuLayout::save_image));
    const auto pal = pal_bytes ? skynet::formats::Palette::parse(*pal_bytes)
                               : data->load_palette();
    CHECK((pal.has_value() && save_bytes.has_value()));
    if (!pal || !save_bytes) {
        return;
    }
    const auto save = skynet::formats::ImgFile::parse(*save_bytes);
    CHECK(save.has_value());
    int bad = 0;
    for (std::uint8_t i : save->pixels()) {
        bad += i != 0 && magenta(*pal, i) ? 1 : 0;
    }
    CHECK_EQ(0, bad);
}

}  // namespace

TEST_SUITE("menu_g8") {

TEST_CASE("menu_g8: test crosshair row") {
    test_crosshair_row();
}

TEST_CASE("menu_g8: test settings keys") {
    test_settings_keys();
}

TEST_CASE("menu_g8: test copy from app data") {
    test_copy_from_app_data();
}

TEST_CASE("menu_g8: test title load tabs") {
    test_title_load_tabs();
}

TEST_CASE("menu_g8: test future shock needs its data") {
    test_future_shock_needs_its_data();
}

TEST_CASE("menu_g8: test multiplayer lit on panel") {
    test_multiplayer_lit_on_panel();
}

TEST_CASE("menu_g8: test host takes text only on a box") {
    test_host_takes_text_only_on_a_box();
}

TEST_CASE("menu_g8: test touch screen keyboard") {
    test_touch_screen_keyboard();
}

TEST_CASE("menu_g8: test mission screen") {
    test_mission_screen();
}

TEST_CASE("menu_g8: test data notice offer") {
    test_data_notice_offer();
}

TEST_CASE("menu_g8: test countdown") {
    test_countdown();
}

TEST_CASE("menu_g8: test shock loading layout") {
    test_shock_loading_layout();
}

TEST_CASE("menu_g8: game data") {
    if (const char* dir = std::getenv("SKYNET_TEST_DATA")) {
        test_palettes_with_data(dir);
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
