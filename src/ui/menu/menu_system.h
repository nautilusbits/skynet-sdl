#pragma once

// Port of SkyNet.Game/Menu/MenuSystem.cs: one menu screen (its items, the
// highlighted one, its navigation) and the menus themselves (a stack of
// screens fed one MenuInput a frame and drawn on the canvas over the game or
// over the title). Everything the menus decide goes out through MenuActions;
// settings are saved through SettingsStore. No GPU until draw().
//
// The screens themselves are screens.h (the title, dialogs and boxes),
// mission_screen.h, net_screens.h and the option screens' own headers; the
// system's open*() calls to them are menu_system_open.cpp, which includes
// them.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "core/look.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_item.h"
#include "settings/menu_settings.h"

namespace skynet::menu {

class MenuPainter;
class MenuSystem;
class MissionScreen;
struct MissionBriefing;

/// One menu screen: its items, the highlighted one, and how it draws.
/// Navigation is the same on every screen: the arrows (or the d-pad) move the
/// highlight to the nearest item that way, an item with adjust takes left /
/// right itself, Accept or a click activates, the pointer highlights what it
/// is over, Back steps out.
class MenuScreen {
public:
    MenuScreen() = default;
    MenuScreen(const MenuScreen&) = delete;
    MenuScreen& operator=(const MenuScreen&) = delete;
    virtual ~MenuScreen() = default;

    /// The menus this screen is open in (it must be open).
    MenuSystem& menu() const { return *menu_; }

    std::vector<MenuItem>& items() { return items_; }
    const std::vector<MenuItem>& items() const { return items_; }

    /// The highlighted item, -1 for none.
    int highlight = 0;

    MenuItem* highlighted() {
        return highlight >= 0 && highlight < static_cast<int>(items_.size())
                   ? &items_[static_cast<std::size_t>(highlight)]
                   : nullptr;
    }
    const MenuItem* highlighted() const {
        return highlight >= 0 && highlight < static_cast<int>(items_.size())
                   ? &items_[static_cast<std::size_t>(highlight)]
                   : nullptr;
    }

    /// The screen's name in logs and tests.
    virtual std::string name() const = 0;

    /// Is the game frozen under it (every in-game screen)?
    virtual bool pauses() const { return true; }

    /// A screen over the game view (the game draws first, the menu darkens
    /// it).
    virtual bool over_game() const;

    /// The screen came up (or back to the top).
    virtual void opened() {}

    /// The screen left the stack (popped, or the menus closed or replaced).
    virtual void closed() {}

    /// The screen takes typed text (SDL's text input stays on while it is
    /// up).
    virtual bool takes_text() const { return false; }

    /// Time passed with the screen on top (a countdown); called before its
    /// input.
    virtual void tick(float seconds) { (void)seconds; }

    /// A box that keeps the screen below it in view (KEEP THESE SETTINGS? over
    /// DISPLAY).
    virtual bool shows_below() const { return false; }

    /// Takes the frame's input first (rebinding); true when it used it.
    virtual bool intercept(const MenuInput& input) {
        (void)input;
        return false;
    }

    /// Back / Esc: by default one screen back.
    virtual void back();

    virtual void draw(MenuPainter& painter) = 0;

    /// Where this screen's DOS pixels go in the window (`window`): the
    /// stretched screen, or a dialog's own scaled frame.
    virtual MenuFrame frame_in(MenuFrame window) const { return window; }

    MenuItem& add(MenuItem item) {
        items_.push_back(std::move(item));
        return items_.back();
    }

    MenuItem* find(std::string_view id) {
        for (MenuItem& item : items_) {
            if (item.id() == id) {
                return &item;
            }
        }
        return nullptr;
    }
    const MenuItem* find(std::string_view id) const {
        for (const MenuItem& item : items_) {
            if (item.id() == id) {
                return &item;
            }
        }
        return nullptr;
    }

    void select(std::string_view id) {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            if (items_[static_cast<std::size_t>(i)].id() == id) {
                highlight = i;
                return;
            }
        }
        highlight = -1;
    }

    /// Moves the highlight to the nearest enabled item in `dir`; past the
    /// edge it wraps to the farthest one the other way.
    void move(const retroeng::Vec2& dir);

    /// This frame's pointer in DOS pixels (as MenuItem::rect), nullopt when
    /// it did not move.
    const std::optional<retroeng::Vec2>& pointer_at() const {
        return pointer_at_;
    }

private:
    friend class MenuSystem;

    void attach(MenuSystem* menu) { menu_ = menu; }
    void update(const MenuInput& input, const MenuFrame& frame);

    MenuSystem* menu_ = nullptr;
    std::vector<MenuItem> items_;
    std::optional<retroeng::Vec2> pointer_at_;
};

/// The menus: a stack of MenuScreen s. Settings are saved through
/// SettingsStore; the menus state their wishes through MenuActions.
class MenuSystem {
public:
    MenuSystem(MenuActions& actions, settings::MenuSettings& settings,
               MenuContext context = MenuContext{},
               std::optional<std::string> settings_path = std::nullopt);

    MenuSystem(const MenuSystem&) = delete;
    MenuSystem& operator=(const MenuSystem&) = delete;

    MenuActions& actions() { return actions_; }
    settings::MenuSettings& settings() { return settings_; }
    const settings::MenuSettings& settings() const { return settings_; }
    MenuContext& context() { return context_; }
    const MenuContext& context() const { return context_; }

    /// Where settings are saved (nullopt: not saved, tests).
    const std::optional<std::string>& settings_path() const {
        return settings_path_;
    }

    /// The last save's result.
    const std::optional<settings::SaveResult>& last_save() const { return last_save_; }

    /// The menus belong to a running game (the Esc menu, the RESTART box)
    /// rather than the title.
    bool in_game() const { return in_game_; }

    MenuScreen* current() {
        return stack_.empty() ? nullptr : stack_.back().get();
    }
    const MenuScreen* current() const {
        return stack_.empty() ? nullptr : stack_.back().get();
    }

    bool is_open() const { return !stack_.empty(); }

    /// The game should not tick (a screen that pauses is up).
    bool pauses_game() const {
        return current() != nullptr && current()->pauses();
    }

    /// The top screen takes typed text.
    bool takes_text() const {
        return current() != nullptr && current()->takes_text();
    }

    /// A short line under the menu ("NOT AVAILABLE"), for a few seconds.
    const std::optional<std::string>& toast() const { return toast_; }

    const std::vector<std::unique_ptr<MenuScreen>>& stack() const {
        return stack_;
    }

    /// The title menu (MAIN1.IMG over the title picture).
    void open_title();

    /// HI-RES TEXTURES over the top screen when it is due.
    void offer_hires_notice();
    void offer_data_notice();

    /// The in-game Esc menu (MAIN2.IMG over the darkened game); pauses.
    void open_pause();

    /// The mission screen: BEGIN / BRIEFING / TACTICAL / STATISTICS.
    MissionScreen& open_mission(const MissionBriefing& briefing);

    /// The network screens over the title, as NEW GAME -> MULTI-PLAYER left
    /// them: the host screen, or the join screen (`join`). Where a network
    /// game returns to.
    void open_network(bool join);

    /// The RESTART MISSION? YES / NO box over the game.
    void open_restart();

    void close();

    /// Takes the screen (allocated with new) onto the stack.
    void push(MenuScreen* screen);

    /// One screen back; off the in-game menu's last screen the game resumes.
    void pop();

    /// Feeds one frame of input to the top screen.
    void update(const MenuInput& input, const MenuFrame& frame,
                float seconds = 0.0f);

    /// Queues the menus on the canvas (call after the game's own canvas,
    /// before Present).
    void draw(MenuPainter& painter);

    void show_toast(std::string text, float seconds = 2.5f);

    /// A setting changed for a trial (a display mode before KEEP THESE
    /// SETTINGS?): handed to the game, not saved.
    void try_settings();

    void clicked();

    /// A setting changed: saved (when there is a path) and handed to the game.
    void changed();

    // The menus' own actions, closing first where the game takes over.
    void start_game(formats::GameKind game, int mission,
                    const campaign::Pilot& pilot);
    void resume();
    void begin_mission();
    void restart_mission();
    void quit_to_title();

private:
    void replace(MenuScreen* screen);
    void close_all();

    MenuActions& actions_;
    settings::MenuSettings& settings_;
    MenuContext context_;
    std::optional<std::string> settings_path_;
    std::optional<settings::SaveResult> last_save_;
    std::vector<std::unique_ptr<MenuScreen>> stack_;
    /// Screens popped or closed during update(): a screen's own callback pops
    /// it and goes on using it, so they are freed when update() returns.
    std::vector<std::unique_ptr<MenuScreen>> retired_;
    bool updating_ = false;
    float toast_left_ = 0.0f;
    // The mission whose briefing last played its movie by itself
    // (open_mission).
    std::optional<std::pair<formats::GameKind, int>> briefed_;
    // UNKNOWN GAME DATA came up this run (once a run).
    bool data_noticed_ = false;
    Look look_;
    bool in_game_ = false;
    std::optional<std::string> toast_;
};

/// Dialogs (panels and boxes) draw over the screen below them; full screens
/// hide it.
bool is_dialog(const MenuScreen& screen);

}  // namespace skynet::menu
