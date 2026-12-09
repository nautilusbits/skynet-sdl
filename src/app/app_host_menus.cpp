// The menus' wiring: their events, the context they read the game through, the
// movies and --menu-script.

#include "app/app_host.h"

#include <cstdio>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/audio/audio_device.h"
#include "retroeng/core/log.h"
#include "retroeng/platform/esrgan_tool.h"
#include "retroeng/platform/bindings.h"
#include "retroeng/platform/key_binds.h"
#include "retroeng/platform/touch_controls.h"

#include "app/app_paths.h"
#include "app/app_tools.h"
#include "app/game_context.h"
#include "app/hires_job.h"
#include "app/menu_script.h"
#include "app/movie_player.h"
#include "app/touch_places.h"
#include "assets/mods/mod_rules.h"
#include "assets/mods/mod_content.h"
#include "audio/sound_bank.h"
#include "audio/sound_fonts.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pilot.h"
#include "gameplay/campaign/save_game.h"
#include "net/master_addresses.h"
#include "storage/user_folder.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_system.h"

namespace skynet::app {

namespace {

using menu::MenuContext;
using menu::MenuEvents;
using menu::MenuSystem;
using menu::WindowKind;
using retroeng::Log;
using retroeng::platform::InputBindings;
using retroeng::platform::KeyBinds;
using retroeng::platform::PadRebind;
using retroeng::platform::Rebind;
using settings::MenuSettings;
using settings::SettingsStore;

/// --mod one,two; "" for --no-mods.
std::vector<std::string> mod_names(std::string_view text) {
    std::vector<std::string> names;
    while (!text.empty()) {
        const std::size_t comma = text.find(',');
        const std::string_view name =
            comma == std::string_view::npos ? text : text.substr(0, comma);
        if (!name.empty()) {
            names.emplace_back(name);
        }
        text = comma == std::string_view::npos ? std::string_view()
                                               : text.substr(comma + 1);
    }
    return names;
}

}  // namespace

void AppHost::wire_menus() {
    wire_bindings();
    wire_menu_events();
    menu_ = std::make_unique<MenuSystem>(*menu_events_, settings_,
                                         menu_context(), settings_path_);
    wire_movies();
}

void AppHost::wire_bindings() {
    bindings_ = std::make_unique<InputBindings>(*input_);
    Rebind::restore(*bindings_, settings_.bindings);
    PadRebind::restore(*bindings_, settings_.pad_bindings);
    key_binds_ = std::make_unique<KeyBinds>(*bindings_);
    key_binds_->restore(settings_.command_binds);
    // Every action's keys in the settings (an action the file lacks keeps its
    // default), so the file lists them all once written; a player's first run
    // writes it at once, defaults and all.
    settings_.bindings = Rebind::snapshot(*bindings_);
    settings_.pad_bindings = PadRebind::snapshot(*bindings_);
    if (AppTools::is_interactive(options_) && !options_.offscreen &&
        SettingsStore::create_if_missing(settings_path_, *bindings_)) {
        Log::info("App", std::string("Wrote the default settings to ") +
                             SettingsStore::file_name);
    }
}

void AppHost::wire_menu_events() {
    menu_events_ = std::make_unique<MenuEvents>();
    menu_events_->on_quit = [this] { quit_ = true; };
    menu_events_->on_resume = [this] { resume_game(); };
    menu_events_->on_begin_mission = [this] { resume_game(); };
    menu_events_->on_restart_mission = [this] { restart_mission(); };
    menu_events_->on_quit_to_title = [this] { quit_to_title(); };
    menu_events_->on_start_game = [this](formats::GameKind game, int number,
                                         const campaign::Pilot& pilot) {
        keyboard_.close(window_.text_inputs());
        start_mission(game, number, pilot);
    };
    menu_events_->on_load_game = [this](int slot) {
        keyboard_.close(window_.text_inputs());
        load_from_menu(slot);
    };
    menu_events_->on_save_game = [this](int slot) { return save_game(slot); };
    menu_events_->on_settings_changed = [this](const MenuSettings& settings) {
        apply_settings(settings);
    };
    menu_events_->on_sound = [this](std::string_view name) {
        if (context_->sounds() != nullptr) {
            context_->sounds()->play_interface(name);
        }
    };
    // START on the network screens: the same start as --host / --join, with
    // --bind's address when the run was given one.
    menu_events_->on_start_net_game = [this](const net::DmRunOptions& o)
        -> std::optional<std::string> {
        keyboard_.close(window_.text_inputs());
        net::DmRunOptions run = o;
        if (options_.net_bind) {
            net::IpAddress bind;
            if (net::IpAddress::try_parse(*options_.net_bind, bind)) {
                run.bind = bind;
            }
        }
        return net_.start(run, NetPlay::From::menu);
    };
    menu_events_->on_stop_net_game = [this] { net_.leave(); };
    // BRIEFING tab: the mission's SEQnn under the tab bar.
    menu_events_->on_play_movie = [this](const std::string& name,
                                         menu::MoviePlace place) {
        movies_->play_briefing(name, place);
    };
}

std::vector<DataFolder> AppHost::data_folders() const {
    std::vector<DataFolder> folders{{home_dir_, home_game_}};
    if (future_shock_dir_) {
        folders.emplace_back(*future_shock_dir_, formats::GameKind::FutureShock);
    }
    return folders;
}

void AppHost::load_from_menu(int slot) {
    movies_->drop_won();
    if (!menu_->in_game()) {
        // The title's LOAD bar may be the other game's save: its data
        // comes first.
        if (const std::optional<TitleSlot> title = title_slot(slot)) {
            slot = title->slot;
            if (title->game != data_->game() && !switch_game(title->game)) {
                menu_->open_title();
                menu_->show_toast("LOAD FAILED");
                return;
            }
        }
    }
    apply_mods(true);
    load_game(slot);
}

MenuContext AppHost::menu_context() {
    MenuContext context;
    // An unknown data release: UNKNOWN GAME DATA over the first title
    // (issue #20; the menus push it unless the settings ignore its key).
    splash_.status("Checking the game data...");
    context.unknown_data = unknown_data(data_folders());
    // A touch screen types on the system's keyboard over it (Android).
    context.keyboard = window_.has_touch_screen()
                           ? menu::KeyboardKind::OnScreen
                           : menu::KeyboardKind::Physical;
    // CONTROLS' TOUCH LAYOUT: the on-screen controls, their buttons and the
    // window's pixels (a touch screen, or --touch).
    context.touch = [this]() -> std::optional<menu::TouchContext> {
        retroeng::platform::TouchControls* touch = window_.touch_settings();
        if (touch == nullptr || controls_ == nullptr) {
            return std::nullopt;
        }
        return menu::TouchContext{touch, &controls_->actions,
                                  TouchPlaces::pixels(window_)};
    };
    context.sky_net_available = true;
    context.future_shock_available = future_shock_dir_.has_value();
    context.enhanced_available = true;
    context.hires_textures = []() -> std::optional<bool> {
        return mods::ModContent::has_textures();
    };
    context.generate_hires = [this]() -> std::unique_ptr<menu::MenuJob> {
        return HiresJob::start(data_, mods_.folder(),
                               storage::cache_folder(),
                               retroeng::platform::EsrganTool::release());
    };
    context.window =
        retroeng::platform::os_info::current() == retroeng::platform::Os::Android
            ? WindowKind::FixedFullscreen
            : WindowKind::Choosable;
    context.bindings = bindings_.get();
    // The display's own sizes: SDL's desktop mode, its usable area and its
    // exclusive modes (AppHost.cs's Display).
    context.display = [this]() -> std::optional<menu::DisplayModes> {
        menu::DisplayModes modes;
        modes.desktop = window_.desktop().size();
        modes.usable = window_.usable();
        for (const retroeng::platform::ScreenMode& mode :
             window_.exclusive_modes()) {
            modes.fullscreen.push_back(mode.size());
        }
        modes.vsync = display_.vsync_modes();
        return modes;
    };
    context.gamepad_name = [this]() -> std::optional<std::string> {
        return window_.gamepad_name();
    };
    context.rumble = [this](float low, float high, int milliseconds) {
        window_.rumble(low, high, milliseconds);
    };
    context.net_connecting = [this] { return net_.connecting(); };
    context.master_address = [this]() -> std::optional<std::string> {
        return net::MasterAddresses::pick(
            options_.net_master.value_or(""), settings_.net.master,
            executable_folder().u8string());
    };
    context.render_scale_in_use = [this]() -> std::optional<int> {
        return renderer_->render_scale_in_use();
    };
    add_menu_lists(context);
    if (options_.mod) {
        context.mods_override = mod_names(*options_.mod);
    }
    return context;
}

void AppHost::add_menu_lists(MenuContext& context) {
    // The MODS screen's list: the mods folder's mods (the two data sets'
    // baked maps are the system mods).
    context.sound_fonts = [this]() {
        return audio::SoundFonts::scan(sound_font_.folder());
    };
    context.mod_list = [this]() {
        return mods::scan_mods(mods_.folder(), mods_.system());
    };
    context.net_levels = [this]() {
        if (const auto bytes =
                data_ ? data_->read_loose(formats::NetLevelList::file_name)
                      : std::nullopt) {
            std::vector<formats::NetLevel> levels =
                formats::NetLevelList::parse(formats::ByteSpan{*bytes});
            if (!levels.empty()) {
                return levels;
            }
        }
        return formats::NetLevelList::built_in();
    };
    context.slot_name = [this](int slot) -> std::optional<std::string> {
        // The title's LOAD bar shows both games' saves (the newer one); the
        // game's own screens show this game's.
        if (menu_ != nullptr && !menu_->in_game()) {
            const std::optional<TitleSlot> title = title_slot(slot);
            return title ? std::optional<std::string>(title->label)
                         : std::nullopt;
        }
        return context_->slots().label(slot);
    };
    context.default_pilot = [this](formats::GameKind game) {
        return game == data_->game() ? campaign::Pilot::defaults(
                                             session().texts().strings())
                                     : campaign::Pilot::defaults();
    };
}

void AppHost::wire_movies() {
    movies_ = std::make_unique<MoviePlayer>(MoviePlayer::Stage{
        options_,
        *menu_,
        window_,
        device_ ? &device_->mixer() : nullptr,
        [this]() -> formats::GameData& { return *data_; },
        [this]() -> campaign::GameSession& { return session(); },
        [this] { return context_ ? context_->sounds() : nullptr; },
        [this] { return movies_allowed(); },
        [this] { menu_events_->quit_to_title(); },
    });
}

void AppHost::start_menu_script() {
    if (!options_.menu_script) {
        return;
    }

    MenuScript::Hands hands{*input_, *controls_, *menu_, *console_,
                            [this] { change_world(WorldChange::View); },
                            [this] { session().soldier().hurt(1e6f); },
                            {},
                            [this](const std::string& file) {
                                pending_shot_ = file;
                            },
                            [this] { quit_ = true; }};
    hands.state = [this] {
        char state[96];
        std::snprintf(state, sizeof state, "; MAP.%03d phase %d detail %d",
                      session().map_number(),
                      static_cast<int>(session().phase()),
                      static_cast<int>(settings_.detail));
        std::string line = state;
        if (!level_) {
            return line + " far - cue -";
        }
        std::snprintf(state, sizeof state, " far %.0f cue %.0f",
                      level_->far(), level_->cue_start());
        return line + state;
    };
    menu_script_ = std::make_unique<MenuScript>(*options_.menu_script,
                                                std::move(hands));
}

}  // namespace skynet::app
