#pragma once

// Port of SkyNet.Game/Menu/MenuActions.cs: what the menus ask of the game (the
// menus never touch the session themselves), the closures the app wires them
// with, and what the menus know of the world around them (MenuContext).

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/mod_catalog.h"
#include "retroeng/net/lan_discovery.h"
#include "retroeng/net/master/master_browser.h"
#include "retroeng/platform/bindings.h"
#include "formats/game_data.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/pilot.h"
#include "ui/menu/display_modes.h"
#include "ui/menu/menu_layout.h"
#include "settings/menu_settings.h"
#include "net/dm_dedicated.h"
#include "net/dm_lan.h"
#include "net/dm_run_options.h"
#include "storage/data_versions.h"

namespace retroeng::platform {
class ActionSet;
class TouchControls;
}  // namespace retroeng::platform

namespace skynet::menu {

/// Where a movie sits: centred on black, or as the BRIEFING tab's
/// (FUN_0012dcad) under the tab bar (clip top y = 14, [0x33abc] = 0xE) over
/// FAKEHEAD.IMG.
enum class MoviePlace { Centred, Briefing };

/// What the menus ask of the game.
class MenuActions {
public:
    virtual ~MenuActions() = default;

    /// NEW GAME -> ONE PLAYER (SkyNET) or FUTURE SHOCK: start that game's
    /// campaign at `mission`, played by `pilot` (the new-game dialog's name
    /// and call sign).
    virtual void start_game(formats::GameKind game, int mission,
                            const campaign::Pilot& pilot) = 0;

    /// BEGIN on the mission screen: the mission starts (the menu has closed).
    virtual void begin_mission() = 0;

    /// RETURN or Esc on the in-game menu (the menu has closed).
    virtual void resume() = 0;

    /// YES in the RESTART MISSION box (the menu has closed).
    virtual void restart_mission() = 0;

    /// YES in QUIT TO MAIN MENU?, NO in the RESTART box, Esc on the mission
    /// screen.
    virtual void quit_to_title() = 0;

    /// YES in QUIT TO DOS? on the title menu.
    virtual void quit() = 0;

    /// A LOAD slot was picked (the menu has closed): load it and resume play.
    /// On the title, 10..19 are Future Shock's slots 0..9 (SlotsScreen).
    virtual void load_game(int slot) = 0;

    /// A SAVE slot was picked: true when the game was written to it (the
    /// screen then says GAME SAVED); false when it was not (the game says
    /// why).
    virtual bool save_game(int slot) = 0;

    /// A setting changed (already saved when the store allows): apply it.
    virtual void settings_changed(const settings::MenuSettings& settings) = 0;

    /// A menu sound by its SOUNDS name (BUTTON1.RAW on a click).
    virtual void sound(std::string_view name) = 0;

    /// START on a network screen: host or join the game `options` describe,
    /// as --host / --join do. Null when it started (a host's arena is up, a
    /// client is connecting), else why not (shown on the screen).
    virtual std::optional<std::string> start_net_game(
        const net::DmRunOptions& options) {
        (void)options;
        return std::string("NETWORK GAMES ARE NOT AVAILABLE");
    }

    /// Back on the join screen while it connects: the connection is given up.
    virtual void stop_net_game() {}

    /// START on the host screen with DEDICATED: a server with no local
    /// player, run in this process behind the SERVER STATUS screen (which
    /// steps it). Null and why when it did not start.
    virtual std::unique_ptr<net::DmDedicated> start_dedicated(
        const net::DmRunOptions& options, std::string& error) {
        (void)options;
        error = "DEDICATED SERVERS ARE NOT AVAILABLE";
        return nullptr;
    }

    /// The SERVER STATUS screen stopped its server.
    virtual void stop_dedicated() {}

    /// A movie (.VID) by name over the menus, as `place` puts it (the
    /// BRIEFING tab's SEQnn).
    virtual void play_movie(const std::string& name, MoviePlace place) {
        (void)name;
        (void)place;
    }
};

/// A dedicated server and, when it did not start, why (MenuActions's
/// StartDedicated out pair).
struct StartDedicatedResult {
    std::unique_ptr<net::DmDedicated> server;
    std::optional<std::string> error;
};

/// MenuActions as closures, for the app's wiring.
class MenuEvents final : public MenuActions {
public:
    std::function<void(formats::GameKind, int, const campaign::Pilot&)>
        on_start_game;
    std::function<void()> on_begin_mission, on_resume, on_restart_mission,
        on_quit_to_title, on_quit;
    std::function<void(int)> on_load_game;
    std::function<bool(int)> on_save_game;
    std::function<void(const settings::MenuSettings&)> on_settings_changed;
    std::function<void(std::string_view)> on_sound;
    std::function<std::optional<std::string>(const net::DmRunOptions&)>
        on_start_net_game;
    std::function<void()> on_stop_net_game;
    std::function<StartDedicatedResult(const net::DmRunOptions&)>
        on_start_dedicated;
    std::function<void()> on_stop_dedicated;
    std::function<void(const std::string&, MoviePlace)> on_play_movie;

    void start_game(formats::GameKind game, int mission,
                    const campaign::Pilot& pilot) override {
        if (on_start_game) {
            on_start_game(game, mission, pilot);
        }
    }
    void begin_mission() override {
        if (on_begin_mission) {
            on_begin_mission();
        }
    }
    void resume() override {
        if (on_resume) {
            on_resume();
        }
    }
    void restart_mission() override {
        if (on_restart_mission) {
            on_restart_mission();
        }
    }
    void quit_to_title() override {
        if (on_quit_to_title) {
            on_quit_to_title();
        }
    }
    void quit() override {
        if (on_quit) {
            on_quit();
        }
    }
    void load_game(int slot) override {
        if (on_load_game) {
            on_load_game(slot);
        }
    }
    bool save_game(int slot) override {
        return on_save_game ? on_save_game(slot) : false;
    }
    void settings_changed(const settings::MenuSettings& settings) override {
        if (on_settings_changed) {
            on_settings_changed(settings);
        }
    }
    void sound(std::string_view name) override {
        if (on_sound) {
            on_sound(name);
        }
    }
    void stop_net_game() override {
        if (on_stop_net_game) {
            on_stop_net_game();
        }
    }
    void stop_dedicated() override {
        if (on_stop_dedicated) {
            on_stop_dedicated();
        }
    }
    void play_movie(const std::string& name, MoviePlace place) override {
        if (on_play_movie) {
            on_play_movie(name, place);
        }
    }

    std::unique_ptr<net::DmDedicated> start_dedicated(
        const net::DmRunOptions& options, std::string& error) override {
        if (!on_start_dedicated) {
            error = "DEDICATED SERVERS ARE NOT AVAILABLE";
            return nullptr;
        }

        StartDedicatedResult result = on_start_dedicated(options);
        error = result.error.value_or("");
        return std::move(result.server);
    }

    std::optional<std::string> start_net_game(
        const net::DmRunOptions& options) override {
        return on_start_net_game
                   ? on_start_net_game(options)
                   : std::optional<std::string>(
                         "NETWORK GAMES ARE NOT AVAILABLE");
    }
};

/// Whether the player picks the window's mode and size (desktop) or the
/// system fixes it fullscreen (Android).
enum class WindowKind { Choosable, FixedFullscreen };

/// A keyboard beside the screen, or one the system draws over it (Android).
enum class KeyboardKind { Physical, OnScreen };

/// Where a menu's background job stands.
enum class MenuJobState { Running, Done, Failed, Cancelled };

/// Work a menu screen started on another thread (GENERATE HI-RES TEXTURES):
/// its progress line, its end and a way to stop it. Read from the menu's
/// thread.
class MenuJob {
public:
    virtual ~MenuJob() = default;

    /// The progress line, upper case.
    virtual std::string status() const = 0;
    virtual MenuJobState state() const = 0;
    /// Why it failed (for the screen); nullopt otherwise.
    virtual std::optional<std::string> error() const = 0;
    /// The mod it makes, turned on when it is done.
    virtual std::string mod_name() const = 0;
    virtual void cancel() = 0;
};

/// What the menus know of the world around them.
/// The on-screen controls TOUCH LAYOUT edits, the game's actions (their
/// buttons) and the window's size (pixels).
struct TouchContext {
    retroeng::platform::TouchControls* controls = nullptr;
    const retroeng::platform::ActionSet* actions = nullptr;
    retroeng::Vec2 screen;
};

struct MenuContext {
    /// Which games have data (FUTURE SHOCK needs its folder).
    bool sky_net_available = true;
    bool future_shock_available = false;

    /// The label of a save slot (0..9; on the title 10..19 are Future
    /// Shock's), nullopt when empty. UI only: the save format is the caller's.
    std::function<std::optional<std::string>(int)> slot_name;

    /// The key bindings the CONTROLS screen shows and changes; null hides
    /// them.
    retroeng::platform::Bindings* bindings = nullptr;

    /// The name and call sign an empty field of the new-game dialog takes, per
    /// game (STRINGS.PRS DefaultName / DefaultSign).
    std::function<campaign::Pilot(formats::GameKind)> default_pilot =
        [](formats::GameKind) { return campaign::Pilot::defaults(); };

    /// The display's sizes for the DISPLAY screen (asked when it opens);
    /// nullopt: only the presets that fit a 1920 x 1080 desktop (tests, a
    /// display SDL cannot read).
    std::function<std::optional<DisplayModes>()> display;

    /// The window the game runs in: FixedFullscreen (Android) hides DISPLAY's
    /// WINDOW and RESOLUTION.
    WindowKind window = WindowKind::Choosable;

    /// How the player types: OnScreen (a touch screen) covers the menu, so the
    /// network screens open with no box in use.
    KeyboardKind keyboard = KeyboardKind::Physical;

    /// The on-screen controls and the window's size in pixels (a touch
    /// screen, or --touch); nullopt hides CONTROLS' TOUCH LAYOUT.
    std::function<std::optional<TouchContext>()> touch = [] {
        return std::optional<TouchContext>();
    };

    /// The render scale (%) the renderer used last frame (AUTO's pick);
    /// nullopt: unknown.
    std::function<std::optional<int>()> render_scale_in_use;

    /// The ENHANCED look can be chosen (its pipeline is hooked up for this
    /// game).
    bool enhanced_available = false;

    /// The connected gamepad's name for the GAMEPAD screen (asked as it
    /// draws); nullopt: none.
    std::function<std::optional<std::string>()> gamepad_name;

    /// Shakes the gamepad (motors 0..1, milliseconds): VIBRATION turned on
    /// tries it.
    std::function<void(float, float, int)> rumble;

    /// The deathmatch arenas (NETLEVEL.PRS) the host screen offers.
    std::function<std::vector<formats::NetLevel>()> net_levels = [] {
        return formats::NetLevelList::built_in();
    };

    /// The join screen's LAN browser, made when the screen opens (nullptr:
    /// none, the screen says so); by default it probes the broadcast
    /// addresses and this machine.
    std::function<std::unique_ptr<retroeng::net::DiscoveryBrowser>()>
        lan_browser = [] { return net::DmLan::start_browser(); };

    /// The master server's address for this run: the settings' net.master, or
    /// --master over it; nullopt: the settings'.
    std::function<std::optional<std::string>()> master_address;

    /// The join screen's INTERNET list on a master server ("host:port");
    /// nullptr when the address cannot be read. By default SkyNET's game id
    /// and this build's protocol.
    std::function<std::unique_ptr<retroeng::net::master::MasterBrowser>(
        const std::string&)>
        master_browser = [](const std::string& address) {
            return retroeng::net::master::MasterBrowser::start(
                address, "skynet", net::DmProtocol::version);
        };

    /// A network game is connecting from the join screen (it waits for the
    /// arena).
    std::function<bool()> net_connecting = [] { return false; };

    /// MODS: the mods folder's mods (read when the screen opens); null lists
    /// none.
    std::function<std::vector<retroeng::ModEntry>()> mod_list;

    /// GAMEPLAY's SOUNDFONT: the .sf2 ids of the soundfonts folder
    /// (audio::SoundFonts, read when the screen opens); empty: MUSIC =
    /// SOUNDFONT is unavailable.
    std::function<std::vector<std::string>()> sound_fonts = [] {
        return std::vector<std::string>{};
    };

    /// This run's --mod list, which stands in for the settings' until the
    /// game quits; nullopt: the settings' list is in use.
    std::optional<std::vector<std::string>> mods_override;

    /// MODS -> GENERATE HI-RES TEXTURES: starts making the hi-res texture mod
    /// in the background; null: no button.
    std::function<std::unique_ptr<MenuJob>()> generate_hires;

    /// A mod with textures is in use (no HI-RES TEXTURES notice then);
    /// nullopt: the notice never comes up (tests, a build without the
    /// enhanced look).
    std::function<std::optional<bool>()> hires_textures;

    /// The games whose data is an unknown release (DataNotice); empty: none.
    std::vector<storage::DataCheck> unknown_data;

    /// The CONTROLS screen's 17 boxes -> action names in bindings().
    std::function<std::optional<std::string>(std::string_view)>
        control_action = [](std::string_view slot)
        -> std::optional<std::string> {
        const std::optional<std::string_view> action =
            MenuLayout::default_control_action(slot);
        if (!action) {
            return std::nullopt;
        }
        return std::string(*action);
    };

    /// The action a CONTROLS slot names, nullopt when the slot is unknown or
    /// the game has no such action.
    std::optional<std::string> action_of(std::string_view slot) const {
        return control_action ? control_action(slot) : std::nullopt;
    }
};

}  // namespace skynet::menu
