// Port of SkyNet.Game/Menu/Screens.cs: the title bar, the dialog panel every
// .IMG dialog is built on, and the screens that need nothing of the port's own:
// NEW GAME, LOAD / SAVE, OPTIONS, DETAIL, CONTROLS, the YES / NO boxes and the
// NAME dialog.

#include "ui/menu/screens.h"

#include "retroeng/platform/bindings.h"

#include "ui/menu/gameplay_screen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "assets/missions/mission_table.h"
#include "gameplay/campaign/pilot.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/hud/hud_state.h"
#include "render/level.h"
#include "ui/menu/display_screen.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/mods_screen.h"
#include "ui/menu/mouse_screen.h"
#include "ui/menu/net_screens.h"
#include "ui/menu/touch_layout_screen.h"

namespace skynet::menu {

using retroeng::platform::Bindings;
using retroeng::platform::Rebind;

namespace {

const retroeng::Vec4 version_colour{0.83f, 0.93f, 0.84f, 0.35f};

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           text.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

// --- MainMenuScreen --------------------------------------------------------

std::string MainMenuScreen::name() const {
    return menu().in_game() ? "pause" : "title";
}

bool MainMenuScreen::pauses() const { return menu().in_game(); }

std::string MainMenuScreen::version_label() {
#ifdef SKYNET_VERSION
    std::string version = SKYNET_VERSION;
#else
    std::string version = "?";
#endif
    const std::size_t plus = version.find('+');
    return "v" +
           (plus == std::string::npos ? version : version.substr(0, plus));
}

void MainMenuScreen::opened() {
    if (!items().empty()) {
        return;
    }

    const bool in_game = menu().in_game();
    const std::string lit =
        std::string(in_game ? MenuLayout::game_bar_lit
                            : MenuLayout::title_bar_lit);
    auto frame = [&lit](int i) {
        return LitArt{lit, i, LayoutPoint{0, 0}};
    };

    MenuItem& first =
        add(MenuItem(in_game ? "return" : "new", MenuLayout::bar_items[0]));
    first.lit = frame(0);
    first.activate = in_game ? std::function<void()>([this] { menu().resume(); })
                             : std::function<void()>([this] {
                                   menu().push(new NewGameScreen());
                               });

    MenuItem& load = add(MenuItem("load", MenuLayout::bar_items[1]));
    load.lit = frame(1);
    load.activate = [this] { menu().push(new SlotsScreen(false)); };

    MenuItem& save = add(MenuItem("save", MenuLayout::bar_items[2]));
    save.lit = frame(2);
    save.enabled = in_game;
    save.activate = [this] { menu().push(new SlotsScreen(true)); };

    MenuItem& options = add(MenuItem("options", MenuLayout::bar_items[3]));
    options.lit = frame(3);
    options.activate = [this] { menu().push(new OptionsScreen()); };

    MenuItem& quit = add(MenuItem("quit", MenuLayout::bar_items[4]));
    quit.lit = frame(4);
    quit.activate = [this, in_game] {
        menu().push(in_game ? ConfirmBox::quit_to_title()
                            : ConfirmBox::quit_game());
    };

    highlight = 0;
}

void MainMenuScreen::back() {
    if (menu().in_game()) {
        menu().resume();
    } else {
        menu().push(ConfirmBox::quit_game());
    }
}

void MainMenuScreen::draw(MenuPainter& p) {
    if (menu().in_game()) {
        p.fill_window(retroeng::Vec4{0.0f, 0.0f, 0.0f, 0.45f});
    } else {
        p.fill_window(MenuPainter::black);
        p.image(MenuLayout::title_image, MenuLayout::title_palette, 0, 0);

        const int line = p.font("FONT0004.FNT") ? p.font("FONT0004.FNT")->line_height()
                                                : 0;
        p.text("FONT0004.FNT", version_label(),
               static_cast<float>(MenuFrame::screen_width) - 2.0f,
               static_cast<float>(MenuFrame::screen_height - line - 1),
               version_colour, retroeng::render::TextAlign::right);
    }

    if (!p.image(menu().in_game() ? MenuLayout::game_bar
                                  : MenuLayout::title_bar,
                 MenuLayout::menu_palette, 0, 0)) {
        p.fill(retroeng::render::Rect{0, 0, MenuFrame::screen_width,
                                      MenuLayout::bar_height},
               retroeng::Vec4{0.16f, 0.22f, 0.22f, 1.0f});
        const std::array<std::string, 5> captions{
            menu().in_game() ? "RETURN" : "NEW GAME", "LOAD", "SAVE",
            "OPTIONS", "QUIT"};
        for (int i = 0; i < static_cast<int>(items().size()); ++i) {
            p.text_in("FONT0003.FNT", captions[static_cast<std::size_t>(i)],
                      items()[static_cast<std::size_t>(i)].rect,
                      MenuPainter::text_pale);
        }
    }

    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

// --- PanelScreen -----------------------------------------------------------

PanelScreen::PanelScreen(std::string image, LayoutSize size, float scale)
    : origin(MenuLayout::centred(size)),
      image_name_(std::move(image)),
      size_(size),
      scale_(scale) {}

MenuFrame PanelScreen::frame_in(MenuFrame window) const {
    return window.panel(
        retroeng::render::Rect{origin.x, origin.y, size_.width, size_.height},
        scale_);
}

retroeng::render::Rect PanelScreen::at(
    const retroeng::render::Rect& r) const {
    return MenuLayout::at(origin, r);
}

LitArt PanelScreen::lit(std::string art, const LayoutPoint& at, int frame) const {
    return LitArt{std::move(art), frame,
                  LayoutPoint{origin.x + at.x, origin.y + at.y}};
}

void PanelScreen::draw(MenuPainter& p) {
    const retroeng::render::Rect panel{origin.x, origin.y, size_.width,
                                       size_.height};
    if (!p.image(image_name_, MenuLayout::menu_palette, origin.x, origin.y)) {
        p.fill(panel, retroeng::Vec4{0.12f, 0.17f, 0.17f, 1.0f});
        p.outline(panel, MenuPainter::text_pale);
    }

    draw_contents(p);
    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

// --- NewGameScreen ---------------------------------------------------------

NewGameScreen::NewGameScreen()
    : PanelScreen(std::string(MenuLayout::new_game_image),
                  MenuLayout::new_game_size, MenuLayout::new_game_scale) {}

void NewGameScreen::opened() {
    if (!items().empty()) {
        return;
    }

    MenuItem& multi = add(MenuItem("multi", at(MenuLayout::new_game_multi)));
    multi.lit = lit(std::string(MenuLayout::new_game_lit),
                    MenuLayout::new_game_lit_at, 0);
    multi.activate = [this] { menu().push(new MultiplayerScreen()); };

    MenuItem& one = add(MenuItem("one", at(MenuLayout::new_game_one)));
    one.lit = lit(std::string(MenuLayout::new_game_lit),
                  MenuLayout::new_game_lit_at, 1);
    one.activate = [this] {
        start(formats::GameKind::SkyNet, menu().context().sky_net_available,
              "SKYNET DATA NOT FOUND");
    };

    MenuItem& future =
        add(MenuItem("futureshock", at(MenuLayout::new_game_future_shock)));
    future.lit = lit(std::string(MenuLayout::new_game_lit),
                     MenuLayout::new_game_lit_at, 3);
    // No Future Shock data: DOS's notice, not the game.
    future.activate = [this] {
        if (!menu().context().future_shock_available) {
            menu().push(NoticeBox::future_shock_missing());
            return;
        }
        menu().push(new PilotScreen(formats::GameKind::FutureShock));
    };

    MenuItem& exit = add(MenuItem("exit", at(MenuLayout::new_game_exit)));
    exit.lit = lit(std::string(MenuLayout::new_game_lit),
                   MenuLayout::new_game_lit_at, 4);
    exit.activate = [this] { menu().pop(); };

    highlight = 1;
}

void NewGameScreen::start(formats::GameKind game, bool available,
                          std::string_view missing) {
    if (!available) {
        menu().show_toast(std::string(missing));
        return;
    }

    menu().push(new PilotScreen(game));
}

// --- SlotsScreen -----------------------------------------------------------

SlotsScreen::SlotsScreen(bool saving)
    : PanelScreen(std::string(saving ? MenuLayout::save_image
                                     : MenuLayout::load_image),
                  MenuLayout::slots_size, MenuLayout::slots_scale),
      saving_(saving) {}

std::string SlotsScreen::name() const {
    return saving_ ? "save" : "load";
}

namespace {

// The tabs on the stone bottom left of LOAD.IMG; a tab's index is its page.
struct SlotsTab {
    std::string_view id;
    std::string_view caption;
    retroeng::render::Rect box;
};
constexpr std::array<SlotsTab, 2> slots_tabs{{
    {"skynet", "SKYNET", retroeng::render::Rect{8, 148, 62, 15}},
    {"shock", "FUTURE SHOCK", retroeng::render::Rect{72, 148, 114, 15}},
}};

}  // namespace

// Tabs only where both games' saves can load: the title's LOAD with Future
// Shock's data.
bool SlotsScreen::tabbed() const {
    return !saving_ && !menu().in_game() &&
           menu().context().future_shock_available;
}

void SlotsScreen::opened() {
    // First opening: SkyNET's page, Future Shock's when SkyNET has no save.
    if (page_ < 0) {
        bool any = false;
        for (int i = 0; i < MenuLayout::slots && menu().context().slot_name;
             ++i) {
            any = any || menu().context().slot_name(i).has_value();
        }
        page_ = tabbed() && !any ? 1 : 0;
    }

    items().clear();
    for (int i = 0; i < MenuLayout::slots; ++i) {
        MenuItem& item =
            add(MenuItem("slot" + std::to_string(i),
                         at(MenuLayout::slot(i))));
        // The page's slot when picked (a tab changes the page in place).
        item.activate = [this, i] {
            const int slot = first() + i;
            if (saving_) {
                // Only a save that reached the disk says so; a refused one
                // leaves the screen up for the game's own message.
                if (menu().actions().save_game(slot)) {
                    menu().show_toast("GAME SAVED");
                    menu().pop();
                }
            } else {
                menu().close();
                menu().actions().load_game(slot);
            }
        };
    }

    refresh_slots();
    add_tabs();
    MenuItem& exit = add(MenuItem("exit", at(MenuLayout::slots_exit)));
    exit.lit = lit(std::string(MenuLayout::slots_exit_lit),
                   LayoutPoint{MenuLayout::slots_exit.x,
                               MenuLayout::slots_exit.y},
                   0);
    exit.activate = [this] { menu().pop(); };

    highlight = -1;
    for (int i = 0; i < static_cast<int>(items().size()); ++i) {
        if (items()[static_cast<std::size_t>(i)].enabled) {
            highlight = i;
            break;
        }
    }
}

// The slots that can be picked on the page shown (SAVE: all).
void SlotsScreen::refresh_slots() {
    for (int i = 0; i < MenuLayout::slots; ++i) {
        bool enabled = saving_;
        if (!enabled && menu().context().slot_name) {
            enabled = menu().context().slot_name(first() + i).has_value();
        }
        items()[static_cast<std::size_t>(i)].enabled = enabled;
    }
}

// A tab shows its game's ten slots, the highlight kept on it (the items
// stay: a tab's own activation must not free it).
void SlotsScreen::add_tabs() {
    if (!tabbed()) {
        return;
    }

    for (int t = 0; t < static_cast<int>(slots_tabs.size()); ++t) {
        const SlotsTab& tab = slots_tabs[static_cast<std::size_t>(t)];
        MenuItem& item = add(MenuItem(std::string(tab.id), at(tab.box)));
        const std::string id(tab.id);
        item.activate = [this, t, id] {
            page_ = t;
            refresh_slots();
            select(id);
        };
    }
}

void SlotsScreen::draw_contents(MenuPainter& p) {
    for (int i = 0; i < MenuLayout::slots; ++i) {
        if (!menu().context().slot_name) {
            break;
        }
        std::optional<std::string> name =
            menu().context().slot_name(first() + i);
        if (!name) {
            continue;
        }
        const retroeng::render::Rect& r =
            items()[static_cast<std::size_t>(i)].rect;
        p.text("FONT0004.FNT", upper(*name),
               static_cast<float>(r.x) + 4.0f,
               static_cast<float>(r.y) + 3.0f, MenuPainter::text_green);
    }

    if (!tabbed()) {
        return;
    }

    // The open game's tab pressed in, the other raised and greyed.
    for (int t = 0; t < static_cast<int>(slots_tabs.size()); ++t) {
        const SlotsTab& tab = slots_tabs[static_cast<std::size_t>(t)];
        const retroeng::render::Rect r = at(tab.box);
        DosDialog::button(p, r, tab.caption, t == page_);
        DosDialog::bevel(p, r, t != page_);
    }
}

// --- OptionsScreen ---------------------------------------------------------

OptionsScreen::OptionsScreen()
    : PanelScreen(std::string(MenuLayout::options_image),
                  LayoutSize{MenuLayout::options_size.width,
                             MenuLayout::options_size.height +
                                 display_bar.height},
                  MenuLayout::options_scale) {}

void OptionsScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();

    MenuItem& sound = add(MenuItem("sound", at(MenuLayout::options_sound)));
    sound.adjust = [this, &s](int d) {
        set([&s, d] {
            s.sound_volume =
                std::clamp(s.sound_volume + d, 0, settings::MenuSettings::volume_steps);
        });
    };
    sound.click_at = [this, &s](float t) {
        set([&s, t] {
            s.sound_volume = static_cast<int>(std::lround(
                t * static_cast<float>(settings::MenuSettings::volume_steps)));
        });
    };

    MenuItem& music = add(MenuItem("music", at(MenuLayout::options_music)));
    music.adjust = [this, &s](int d) {
        set([&s, d] {
            s.music_volume =
                std::clamp(s.music_volume + d, 0, settings::MenuSettings::volume_steps);
        });
    };
    music.click_at = [this, &s](float t) {
        set([&s, t] {
            s.music_volume = static_cast<int>(std::lround(
                t * static_cast<float>(settings::MenuSettings::volume_steps)));
        });
    };

    MenuItem& stereo = add(MenuItem("stereo", at(MenuLayout::options_stereo)));
    stereo.lit = lit(std::string(MenuLayout::options_lit),
                     MenuLayout::options_lit_at, 2);
    stereo.activate = [this, &s] {
        set([&s] { s.reverse_stereo = !s.reverse_stereo; });
    };

    for (int i = 0; i < 3; ++i) {
        const enemies::DifficultyLevel level =
            static_cast<enemies::DifficultyLevel>(i);
        MenuItem& item = add(MenuItem(
            "difficulty" + std::to_string(i),
            at(MenuLayout::options_difficulty[static_cast<std::size_t>(i)])));
        item.lit = lit(std::string(MenuLayout::options_lit),
                       MenuLayout::options_lit_at, 3 + i);
        item.activate = [this, &s, level] {
            set([&s, level] { s.difficulty = level; });
        };
    }

    MenuItem& controls =
        add(MenuItem("controls", at(MenuLayout::options_controls)));
    controls.lit = lit(std::string(MenuLayout::options_lit),
                       MenuLayout::options_lit_at, 9);
    controls.activate = [this] { menu().push(new ControlsScreen()); };

    MenuItem& detail = add(MenuItem("detail", at(MenuLayout::options_detail)));
    detail.lit = lit(std::string(MenuLayout::options_lit),
                     MenuLayout::options_lit_at, 10);
    detail.activate = [this] { menu().push(new DetailScreen()); };

    MenuItem& exit = add(MenuItem("exit", at(MenuLayout::options_exit)));
    exit.lit = lit(std::string(MenuLayout::options_lit),
                   MenuLayout::options_lit_at, 11);
    exit.activate = [this] { menu().pop(); };

    MenuItem& display = add(MenuItem("display", at(display_bar)));
    display.activate = [this] { menu().push(new DisplayScreen()); };

    MenuItem& mods = add(MenuItem("mods", at(mods_bar)));
    mods.activate = [this] { menu().push(new ModsScreen()); };

    highlight = 0;
}

void OptionsScreen::set(const std::function<void()>& change) {
    change();
    menu().changed();
}

void OptionsScreen::bar(MenuPainter& p, const retroeng::render::Rect& track,
                        int value) {
    const int w = (track.width - 2) *
                  std::clamp(value, 0, settings::MenuSettings::volume_steps) /
                  settings::MenuSettings::volume_steps;
    p.fill(retroeng::render::Rect{track.x + 1, track.y + 1, w,
                                  track.height - 2},
           retroeng::Vec4{0.35f, 0.85f, 0.45f, 0.85f});
}

void OptionsScreen::draw_contents(MenuPainter& p) {
    DosDialog::button(p, at(display_bar), "DISPLAY");
    DosDialog::button(p, at(mods_bar), "MODS");

    settings::MenuSettings& s = menu().settings();
    bar(p, find("sound")->rect, s.sound_volume);
    bar(p, find("music")->rect, s.music_volume);
    if (s.reverse_stereo) {
        p.mark(*find("stereo"), lit(std::string(MenuLayout::options_lit),
                                     MenuLayout::options_lit_at, 2));
    }

    const int d = static_cast<int>(s.difficulty);
    p.mark(*find("difficulty" + std::to_string(d)),
           lit(std::string(MenuLayout::options_lit),
               MenuLayout::options_lit_at, 6 + d));
}

// --- DetailScreen ----------------------------------------------------------

DetailScreen::DetailScreen()
    : PanelScreen(std::string(MenuLayout::detail_image),
                  MenuLayout::detail_size, MenuLayout::detail_scale) {}

void DetailScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    for (int i = 0; i < 3; ++i) {
        const Detail d = static_cast<Detail>(i);
        MenuItem& item = add(MenuItem(
            "detail" + std::to_string(i),
            at(MenuLayout::detail_levels[static_cast<std::size_t>(i)])));
        item.lit = lit(std::string(MenuLayout::detail_lit),
                       MenuLayout::detail_lit_at, i);
        item.activate = [this, &s, d] { set([&s, d] { s.detail = d; }); };
    }

    // DOS's RESOLUTION pair is GAMEPLAY now: the HUD art set it chose is the
    // console's `hud` and the settings' hudArt.
    MenuItem& gameplay =
        add(MenuItem("gameplay", at(MenuLayout::detail_gameplay)));
    gameplay.activate = [this] { menu().push(new GameplayScreen()); };

    MenuItem& exit = add(MenuItem("exit", at(MenuLayout::detail_exit)));
    exit.lit = lit(std::string(MenuLayout::detail_lit),
                   MenuLayout::detail_lit_at, 10);
    exit.activate = [this] { menu().pop(); };

    highlight = static_cast<int>(s.detail);
}

void DetailScreen::set(const std::function<void()>& change) {
    change();
    menu().changed();
}

namespace {

/// The HD textures' size per DETAIL (LOW, MED, HIGH).
constexpr std::array<const char*, 3> detail_texture_hint = {
    "HD TEXTURES 1/4, NEXT MAP", "HD TEXTURES 1/2, NEXT MAP",
    "HD TEXTURES FULL, NEXT MAP"};

/// The hint's line: the stone's top, above GAMEPLAY.
constexpr retroeng::render::Rect detail_hint{
    MenuLayout::detail_resolution_area.x,
    MenuLayout::detail_resolution_area.y + 1,
    MenuLayout::detail_resolution_area.width, 11};

}  // namespace

void DetailScreen::draw_contents(MenuPainter& p) {
    const settings::MenuSettings& s = menu().settings();
    const int d = static_cast<int>(s.detail);
    p.mark(*find("detail" + std::to_string(d)),
           lit(std::string(MenuLayout::detail_lit),
               MenuLayout::detail_lit_at, 3 + d));
    // The stone over DOS's RESOLUTION caption and its two buttons, GAMEPLAY on
    // it.
    DosDialog::plain(p, at(MenuLayout::detail_resolution_area));
    DosDialog::button(p, at(MenuLayout::detail_gameplay),
                      GameplayScreen::caption);
    // DETAIL also sizes the HD textures (HdDetail), taken at the next map's
    // load.
    p.text_in(DosDialog::font, detail_texture_hint[static_cast<std::size_t>(d)],
              at(detail_hint), DosDialog::pending);
}

// --- ControlsScreen --------------------------------------------------------

ControlsScreen::ControlsScreen()
    : PanelScreen(std::string(MenuLayout::controls_image),
                  MenuLayout::controls_size, MenuLayout::controls_scale) {}

int ControlsScreen::action_of(std::string_view slot) const {
    Bindings* b = menu().context().bindings;
    std::optional<std::string> name = menu().context().action_of(slot);
    if (b == nullptr || !name) {
        return -1;
    }
    return b->find(*name);
}

void ControlsScreen::opened() {
    if (!items().empty()) {
        return;
    }

    for (int i = 0; i < static_cast<int>(MenuLayout::control_boxes.size());
         ++i) {
        const ControlBox& box =
            MenuLayout::control_boxes[static_cast<std::size_t>(i)];
        const int index = i;
        MenuItem& item =
            add(MenuItem(std::string(box.slot), at(box.box)));
        item.enabled = action_of(box.slot) >= 0;
        item.activate = [this, index] {
            capturing_ = index;
            armed_ = false;
        };
    }

    MenuItem& gamepad =
        add(MenuItem("gamepad", at(MenuLayout::controls_joystick)));
    gamepad.activate = [this] { menu().push(new GamepadScreen()); };

    MenuItem& mouse = add(MenuItem("mouse", at(MenuLayout::controls_mouse)));
    mouse.lit = lit(std::string(MenuLayout::controls_lit),
                    MenuLayout::controls_lit_at, 1);
    mouse.activate = [this] { menu().push(new MouseScreen()); };

    MenuItem& defaults =
        add(MenuItem("default", at(MenuLayout::controls_default)));
    defaults.lit = lit(std::string(MenuLayout::controls_lit),
                       MenuLayout::controls_lit_at, 2);
    defaults.activate = [this] { reset_defaults(); };

    MenuItem& exit = add(MenuItem("exit", at(MenuLayout::controls_exit)));
    exit.lit = lit(std::string(MenuLayout::controls_lit),
                   MenuLayout::controls_lit_at, 3);
    exit.activate = [this] { menu().pop(); };

    highlight = -1;
    for (int i = 0; i < static_cast<int>(items().size()); ++i) {
        if (items()[static_cast<std::size_t>(i)].enabled) {
            highlight = i;
            break;
        }
    }

    // A touch screen's TOUCH LAYOUT: the first row, a bar over the art (the
    // art has no room), highlighted first. Added last, so the boxes keep
    // their item indices.
    if (menu().context().touch()) {
        MenuItem& touch =
            add(MenuItem(std::string(TouchLayoutScreen::id), at(touch_bar)));
        touch.activate = [this] { menu().push(new TouchLayoutScreen()); };
        highlight = static_cast<int>(items().size()) - 1;
    }
}

// With the TOUCH LAYOUT bar, the panel takes its room too.
MenuFrame ControlsScreen::frame_in(MenuFrame window) const {
    if (find(TouchLayoutScreen::id) == nullptr) {
        return PanelScreen::frame_in(window);
    }
    return window.panel(
        retroeng::render::Rect{origin.x, origin.y + touch_bar.y, size().width,
                               size().height - touch_bar.y},
        scale());
}

void ControlsScreen::reset_defaults() {
    Bindings* b = menu().context().bindings;
    if (b != nullptr) {
        b->reset_bindings();
    }
    menu().settings().bindings =
        b != nullptr ? Rebind::snapshot(*b)
                     : std::map<std::string, std::vector<std::string>>{};
    menu().changed();
}

bool ControlsScreen::intercept(const MenuInput& input) {
    if (capturing_ < 0) {
        return false;
    }

    // The first frame after the press that opened the box carries that
    // press; skip it.
    if (!armed_) {
        armed_ = true;
        return true;
    }

    if (input.back) {
        capturing_ = -1;
        return true;
    }

    Bindings* b = menu().context().bindings;
    if (!input.control.empty() && b != nullptr) {
        std::vector<int> boxes;
        boxes.reserve(MenuLayout::control_boxes.size());
        for (const ControlBox& box : MenuLayout::control_boxes) {
            boxes.push_back(action_of(box.slot));
        }

        const int action = boxes[static_cast<std::size_t>(capturing_)];
        if (Rebind::apply(*b, action, input.control, boxes)) {
            menu().settings().bindings = Rebind::snapshot(*b);
            menu().changed();
        }

        capturing_ = -1;
    }

    return true;
}

void ControlsScreen::back() {
    capturing_ = -1;
    MenuScreen::back();
}

std::string ControlsScreen::short_name(std::string_view control) {
    std::string s = upper(control);
    for (const std::pair<std::string_view, std::string_view>& side :
         {std::pair<std::string_view, std::string_view>{"LEFT ", "L "},
          std::pair<std::string_view, std::string_view>{"RIGHT ", "R "}}) {
        if (starts_with(s, side.first) && s.size() > side.first.size()) {
            s = std::string(side.second) + s.substr(side.first.size());
        }
    }

    if (s == "L MOUSE") {
        return "MOUSE L";
    }
    if (s == "R MOUSE") {
        return "MOUSE R";
    }
    if (s == "MIDDLE MOUSE") {
        return "MOUSE M";
    }
    if (s == "PAGEUP") {
        return "PG UP";
    }
    if (s == "PAGEDOWN") {
        return "PG DN";
    }
    return s;
}

void ControlsScreen::draw_contents(MenuPainter& p) {
    // DOS's JOYSTICK button (an analogue PC stick) is the port's GAMEPAD.
    DosDialog::button(p, at(MenuLayout::controls_joystick), "GAMEPAD");
    if (const MenuItem* touch = find(TouchLayoutScreen::id)) {
        DosDialog::button(p, touch->rect,
                          std::string(TouchLayoutScreen::caption));
    }
    Bindings* b = menu().context().bindings;
    for (int i = 0;
         i < static_cast<int>(MenuLayout::control_boxes.size()); ++i) {
        const MenuItem& item = items()[static_cast<std::size_t>(i)];
        const int action = action_of(item.id());
        std::string label;
        if (i == capturing_) {
            label = "?";
        } else if (action < 0 || b == nullptr) {
            label = "---";
        } else {
            const std::vector<std::string> bindings = b->bindings(action);
            label = bindings.empty() ? "---" : short_name(bindings.front());
        }

        p.text_in("FONT0004.FNT", label, item.rect,
                  i == capturing_ ? retroeng::Vec4{1.0f, 0.85f, 0.4f, 1.0f}
                                  : MenuPainter::text_green);
    }
}

// --- ConfirmBox ------------------------------------------------------------

ConfirmBox::ConfirmBox(std::string name, std::string image,
                       std::function<void()> yes, std::function<void()> no)
    : PanelScreen(image, MenuLayout::box_size, MenuLayout::box_scale),
      name_(std::move(name)),
      yes_(std::move(yes)),
      no_(std::move(no)) {
    lit_ = image == MenuLayout::restart_image
               ? std::string(MenuLayout::restart_lit)
               : std::string(MenuLayout::quit_lit);
}

ConfirmBox* ConfirmBox::quit_game() {
    ConfirmBox* box =
        new ConfirmBox("quit", std::string(MenuLayout::quit_image), {}, {});
    box->yes_ = [box] { box->menu().actions().quit(); };
    box->no_ = [box] { box->menu().pop(); };
    return box;
}

ConfirmBox* ConfirmBox::quit_to_title() {
    ConfirmBox* box = new ConfirmBox(
        "quitmain", std::string(MenuLayout::quit_main_image), {}, {});
    box->yes_ = [box] { box->menu().quit_to_title(); };
    box->no_ = [box] { box->menu().pop(); };
    return box;
}

ConfirmBox* ConfirmBox::restart() {
    ConfirmBox* box = new ConfirmBox(
        "restart", std::string(MenuLayout::restart_image), {}, {});
    box->yes_ = [box] { box->menu().restart_mission(); };
    box->no_ = [box] { box->menu().quit_to_title(); };
    return box;
}

ConfirmBox* ConfirmBox::stop_server(std::function<void(float)> keep_running,
                                    std::function<void()> stop) {
    ConfirmBox* box =
        new ConfirmBox("stopserver", std::string(MenuLayout::quit_image), {},
                       {});
    box->yes_ = std::move(stop);
    box->no_ = [box] { box->menu().pop(); };
    box->caption_ = "STOP THE SERVER?";
    box->tick_ = std::move(keep_running);
    return box;
}

void ConfirmBox::tick(float seconds) {
    if (tick_) {
        tick_(seconds);
    }
}

void ConfirmBox::opened() {
    if (!items().empty()) {
        return;
    }

    MenuItem& yes = add(MenuItem("yes", at(MenuLayout::box_yes)));
    yes.lit = lit(lit_, MenuLayout::box_lit_at, 0);
    yes.activate = [this] {
        if (yes_) {
            yes_();
        }
    };

    MenuItem& no = add(MenuItem("no", at(MenuLayout::box_no)));
    no.lit = lit(lit_, MenuLayout::box_lit_at, 1);
    no.activate = [this] {
        if (no_) {
            no_();
        }
    };

    highlight = 0;
}

void ConfirmBox::back() {
    if (no_) {
        no_();
    } else {
        menu().pop();
    }
}

void ConfirmBox::draw(MenuPainter& p) {
    if (menu().stack().size() == 1 && menu().in_game()) {
        p.fill_window(retroeng::Vec4{0.0f, 0.0f, 0.0f, 0.45f});
    }

    PanelScreen::draw(p);
    if (caption_) {
        // OPTIONS.IMG's stone over the baked question, then the port's own in
        // the dialogs' font.
        const retroeng::render::Rect r = at(caption_rect);
        if (!p.image_tiled(MenuLayout::options_image, MenuLayout::menu_palette,
                           DosDialog::stone, r)) {
            p.fill(r, retroeng::Vec4{0.12f, 0.17f, 0.17f, 1.0f});
        }

        p.text_in(DosDialog::font, *caption_, r, MenuPainter::text_pale);
    }
}

// --- NoticeBox -------------------------------------------------------------

NoticeBox::NoticeBox(std::string name, std::string image, std::string lit)
    : PanelScreen(std::move(image), MenuLayout::notice_size,
                  MenuLayout::new_game_scale),
      name_(std::move(name)),
      lit_(std::move(lit)) {}

NoticeBox* NoticeBox::future_shock_missing() {
    return new NoticeBox("fsmissing",
                         std::string(MenuLayout::future_shock_missing),
                         std::string(MenuLayout::future_shock_missing_lit));
}

void NoticeBox::opened() {
    if (!items().empty()) {
        return;
    }

    MenuItem& ok = add(MenuItem("ok", at(MenuLayout::notice_ok)));
    ok.lit = lit(lit_, MenuLayout::notice_lit_at, 0);
    ok.activate = [this] { menu().pop(); };
    highlight = 0;
}

// --- PilotScreen -----------------------------------------------------------

PilotScreen::PilotScreen(formats::GameKind game)
    : PanelScreen(std::string(MenuLayout::name_image), MenuLayout::name_size,
                  MenuLayout::name_scale),
      game_(game) {
    origin = MenuLayout::name_origin;
}

void PilotScreen::opened() {
    if (!items().empty()) {
        return;
    }

    text_[0] = campaign::Pilot::clean(menu().settings().player_name,
                                      campaign::Pilot::name_length);
    text_[1] = campaign::Pilot::clean(menu().settings().call_sign,
                                      campaign::Pilot::call_sign_length);

    // A click only puts the cursor in a field; Enter moves on.
    MenuItem& name = add(MenuItem("name", at(MenuLayout::name_field)));
    name.activate = [this] { highlight = accepting_ ? 1 : 0; };

    MenuItem& callsign = add(MenuItem("callsign", at(MenuLayout::call_sign_field)));
    callsign.activate = [this] {
        if (accepting_) {
            accept();
        }
    };

    highlight = 0;
}

int PilotScreen::length(int field) {
    return field == 0 ? campaign::Pilot::name_length
                      : campaign::Pilot::call_sign_length;
}

bool PilotScreen::intercept(const MenuInput& input) {
    accepting_ = input.accept;
    const int field = std::clamp(highlight, 0, 1);
    bool used = false;
    if (!input.typed.empty()) {
        text_[field] = campaign::Pilot::clean(
            text_[field] + input.typed, length(field));
        used = input.typed.find(' ') != std::string::npos;
    }

    if (input.erase) {
        if (!text_[field].empty()) {
            text_[field].pop_back();
        }
        used = true;
    }

    return used;
}

std::string PilotScreen::text(int field) const {
    return field == 1 ? text_[1] : text_[0];
}

campaign::Pilot PilotScreen::pilot() const {
    campaign::Pilot defaults = campaign::Pilot::defaults();
    if (menu().context().default_pilot) {
        defaults = menu().context().default_pilot(game_);
    }
    return campaign::Pilot::from_fields(text_[0], text_[1], defaults);
}

void PilotScreen::accept() {
    const campaign::Pilot pair = pilot();
    menu().settings().player_name = pair.name;
    menu().settings().call_sign = pair.call_sign;
    menu().changed();
    const std::vector<missions::Mission>& missions =
        missions::MissionTable::for_game(game_).missions();
    const int first = missions.empty() ? 0 : missions.front().number;
    menu().start_game(game_, first, pair);
}

void PilotScreen::draw(MenuPainter& p) {
    const retroeng::render::Rect panel{origin.x, origin.y, size().width,
                                       size().height};
    if (!p.image(image_name(), MenuLayout::menu_palette, origin.x, origin.y)) {
        p.fill(panel, retroeng::Vec4{0.12f, 0.17f, 0.17f, 1.0f});
        p.outline(panel, MenuPainter::text_pale);
        p.text(MenuLayout::name_font, "NAME",
               static_cast<float>(origin.x) + 36.0f,
               static_cast<float>(origin.y) +
                   static_cast<float>(MenuLayout::name_text_at[0].y),
               MenuPainter::text_pale);
        p.text(MenuLayout::name_font, "CALLSIGN",
               static_cast<float>(origin.x) + 20.0f,
               static_cast<float>(origin.y) +
                   static_cast<float>(MenuLayout::name_text_at[1].y),
               MenuPainter::text_pale);
    }

    const retroeng::Vec4 colour =
        p.palette_colour(MenuLayout::menu_palette, MenuLayout::name_text_index)
            .value_or(MenuPainter::text_pale);
    for (int i = 0; i < 2; ++i) {
        const bool editing = i == highlight && menu().current() == this;
        const std::string line =
            text_[static_cast<std::size_t>(i)] +
            (editing ? std::string(MenuLayout::name_cursor) : std::string());
        const float x = static_cast<float>(origin.x) +
                        static_cast<float>(
                            MenuLayout::name_text_at[static_cast<std::size_t>(i)]
                                .x);
        const float y = static_cast<float>(origin.y) +
                        static_cast<float>(
                            MenuLayout::name_text_at[static_cast<std::size_t>(i)]
                                .y);
        p.text(MenuLayout::name_font, line, x + 1.0f, y + 1.0f,
               MenuPainter::black);
        p.text(MenuLayout::name_font, line, x, y, colour);
    }
}

// --- is_dialog -------------------------------------------------------------

bool is_dialog(const MenuScreen& screen) {
    return dynamic_cast<const PanelScreen*>(&screen) != nullptr;
}

}  // namespace skynet::menu
