// SkyNet.App/AppHost.cs: the host's parts put together, a frame's keys, a
// tick, and the loop's host. The frame is the engine's FixedLoop: pump the
// window, the mode's own pump, the ticks due, then one draw (PlayMode or
// TitleMode hands the draw back here as DrawFrame).

#include "app/app_host.h"

#include <chrono>
#include <string>
#include <utility>

#include "retroeng/audio/audio_capture.h"
#include "retroeng/audio/audio_device.h"
#include "retroeng/core/command_history.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/dev_console.h"
#include "retroeng/core/frame_capture.h"
#include "retroeng/core/log.h"
#include "retroeng/core/prof.h"
#include "retroeng/platform/bindings.h"
#include "retroeng/platform/console_input.h"
#include "retroeng/platform/gamepad_map.h"
#include "retroeng/platform/input.h"
#include "retroeng/platform/key_binds.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/console_view.h"

#include "app/app_format.h"
#include "app/app_mode.h"
#include "app/app_modes.h"
#include "app/app_zones.h"
#include "app/game_context.h"
#include "app/hud_listener.h"
#include "app/menu_script.h"
#include "app/movie_player.h"
#include "app/resource_churn.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "render/actors/enemy_renderer.h"
#include "render/enhanced/enhanced_effects.h"
#include "ui/hud/dm_hud.h"
#include "ui/hud/dos_hud.h"
#include "ui/hud/end_banner.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/screens.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

using campaign::GameSession;
using campaign::SessionPhase;
using menu::MenuFrame;
using menu::MenuInput;
using retroeng::Log;
using retroeng::Vec3;
using retroeng::platform::Capture;
using retroeng::platform::Input;

}  // namespace

AppHost::AppHost(Options options, retroeng::LogRing& log,
                 std::optional<net::DmRunOptions> net_run)
    : options_(std::move(options)),
      log_(&log),
      net_run_(std::move(net_run)),
      loading_(
          splash_, [this] { return loading_canvas(); },
          [this] {
              // One thread: nobody else answers the window meanwhile. Split:
              // the frame build is drained and main shows the packet.
              if (frame_build_ == nullptr) {
                  window_.pump_events(*input_);
              } else {
                  change_world(WorldChange::View);
              }
          }),
      irradiance_(data_print_, loading_, [this] { return poll_bake(); }),
      dev_overlay_(options_, settings_, settings_path_),
      editor_(options_.editor_link),
      demos_(*this, net_, demo_clock_, options_, settings_),
      net_(*this, demo_clock_),
      stereo_(options_, settings_, settings_path_, window_) {
    // The C# host's Mode is derived (AppHost.cs): no map or a menu off the game
    // is the title, else the play. The port switches it at the events; the
    // title stands until one of them replaces it, so the first frame before any
    // map (or a demo's own start) has a mode to hand.
    mode_ = make_title_mode();
}

AppHost::~AppHost() {
    // run() left by an exception may leave the frame build running: stop it
    // (its thread joins after the frame in hand) before the level it reads
    // goes.
    frame_build_.reset();
    level_.reset();
    if (level_scope_marked_ && renderer_) {
        renderer_->release(level_scope_);
    }
}

campaign::GameSession& AppHost::session() const noexcept {
    return context_->session();
}

hud::DosHud& AppHost::hud() const noexcept { return context_->hud(); }

weapons::ViewModel& AppHost::view_model() const noexcept {
    return context_->view_model();
}

LoadingCanvas AppHost::loading_canvas() const {
    if (context_ == nullptr || renderer_ == nullptr) {
        return LoadingCanvas();
    }
    return LoadingCanvas{&context_->menu_painter(), renderer_.get(),
                         data_->game()};
}

IrradianceLoader::Wait AppHost::poll_bake() {
    if (!window_.pump_events(*input_)) {
        quit_ = true;
        return IrradianceLoader::Wait::abandon;
    }
    const bool back = input_->was_pressed(controls_->pause) ||
                      input_->was_pressed(retroeng::platform::MenuKey::Back);
    return back ? IrradianceLoader::Wait::abandon
                : IrradianceLoader::Wait::go_on;
}

void AppHost::set_mode(std::unique_ptr<AppMode> mode) {
    mode_ = std::move(mode);
}

void AppHost::enter_mode(RunMode mode) {
    set_mode(mode == RunMode::deathmatch ? make_deathmatch_mode()
                                         : make_play_mode());
}

bool AppHost::frozen() const noexcept {
    if (options_.freeze || demos_.holds()) {
        return true;
    }
    if (level_ == nullptr) {
        return true;
    }
    // The automap pauses the campaign (AppHost.Frozen's `automap.IsOpen`).
    if (automap_.is_open()) {
        return true;
    }
    // AppHost.Frozen: a menu off the game always stands it still; a menu
    // that pauses and the console only outside a deathmatch (a network game
    // has no local pause).
    if (menu_ != nullptr && menu_->is_open() && !menu_->in_game()) {
        return true;
    }
    if (dm() != nullptr) {
        return false;
    }
    if (console_ && console_->is_open()) {
        return true;
    }
    return menu_ != nullptr && menu_->pauses_game();
}

// ---- The console (AppHost.Commands.cs) ------------------------------------

void AppHost::console_started() {
    menu_->close();
    if (!console_->is_open()) {
        resume_game();
    }
}

bool AppHost::console_frame(float seconds) {
    const bool was_open = console_->is_open();
    // A key-binding screen waiting for a key, or a menu's text field, keeps
    // the console shut (and the text input for itself).
    const auto* controls =
        dynamic_cast<const menu::ControlsScreen*>(menu_->current());
    const bool capturing = controls != nullptr && controls->capturing() >= 0;
    const bool typing = menu_->is_open() && menu_->takes_text();
    const bool chatting = dm() != nullptr && dm()->chat().is_open();
    // A text field or the chat line wants typed text as the console does
    // (claimed first, so a hand-over in one frame keeps the text input on);
    // on Android this raises the on-screen keyboard.
    keyboard_.frame(window_.text_inputs(),
                    KeyboardFrame{typing || chatting,
                                  input_->was_clicked(
                                      retroeng::platform::Pointer::Left),
                                  window_.text_input()});
    if (!retroeng::platform::ConsoleInput::update(
            *console_, *input_, &window_, seconds,
            /*enabled=*/!capturing && !typing && !chatting)) {
        return false;
    }

    if (console_->is_open() && !was_open) {
        window_.capture_mouse(Capture::Off);
    } else if (!console_->is_open() && was_open && level_ != nullptr &&
               !menu_->is_open()) {
        resume_game();
    }
    return true;
}

// ---- The automap (AppHost.Automap.cs) --------------------------------------

bool AppHost::open_automap() {
    if (level_ == nullptr || dm() != nullptr ||
        session().phase() != SessionPhase::Playing ||
        !session().soldier().alive()) {
        return false;
    }

    change_world(WorldChange::View);
    automap_.open(session());
    window_.capture_mouse(Capture::Off);
    return true;
}

bool AppHost::automap_frame(float seconds) {
    const AutomapOverlay::Step step =
        automap_.frame(level_.get(), *input_, *controls_, *renderer_,
                       window_.height(), seconds);
    if (step == AutomapOverlay::Step::closed) {
        resume_game();
    }
    return step != AutomapOverlay::Step::shut;
}

// ---- The keys ----------------------------------------------------------------

void AppHost::game_keys_or_menu(float seconds) {
    if (!menu_->is_open()) {
        // The automap's frame, else its key (AppHost.cs's GameKeysOrMenu).
        if (automap_frame(seconds)) {
            return;
        }
        if (input_->was_pressed(controls_->automap) && open_automap()) {
            return;
        }

        // This frame's Esc opens the menu; the menu reads input from the next
        // frame on.
        if (input_->was_pressed(controls_->pause) && level_ != nullptr) {
            menu_->open_pause();
            window_.capture_mouse(Capture::Off);
        } else if (input_->was_pressed(controls_->quick_save) &&
                   level_ != nullptr) {
            hud().show_status(save_game(campaign::SaveSlots::quick_slot)
                                  ? "GAME SAVED"
                                  : "CANNOT SAVE NOW");
        } else if (input_->was_pressed(controls_->quick_load) &&
                   level_ != nullptr) {
            load_game(campaign::SaveSlots::quick_slot);
        } else if (level_ != nullptr && key_binds_ != nullptr) {
            // A bound key's console line, run as if typed (a network game's
            // guards hold).
            if (const auto said =
                    key_binds_->run(input_->last_control(), *commands_)) {
                for (const std::string& line : *said) {
                    if (!line.empty()) {
                        Log::info("Bind", line);
                    }
                }
            }
        }
        return;
    }

    const retroeng::platform::Resolution target = renderer_->target();
    const int width = target.width > 0 ? target.width : window_.width();
    const int height = target.height > 0 ? target.height : window_.height();
    MenuInput menu_input = MenuInput::from(
        *input_, [this](float x, float y) { return renderer_->canvas_point(x, y); });
    menu_input.held = input_->is_held(retroeng::platform::Pointer::Left);
    menu_->update(menu_input, MenuFrame(width, height), seconds);
    movies_->idle_title(menu_input, seconds);
    if (menu_input.wheel != 0.0f) {
        // The menu had the wheel: it adds up until a latch, which menus do not
        // make.
        input_->clear_mouse();
    }
}

bool AppHost::net_keys() { return net_.keys(*input_); }

void AppHost::resume_game() {
    input_->latch();
    menu_click_ = MenuClick::held;
    if (loop_ != nullptr) {
        loop_->reset();
    }
    if (!options_.offscreen) {
        window_.capture_mouse(Capture::On);
    }
}

// ---- A tick ------------------------------------------------------------------

void AppHost::simulate(const retroeng::TickInput& tick, bool watching) {
    // The game stands still under the title and under a menu that pauses it.
    if (frozen()) {
        return;
    }

    retroeng::TickInput latched = tick;

    // The click that closed a menu is still held: no shot until it is let go
    // (#30).
    if (menu_click_ == MenuClick::held) {
        menu_click_ = controls_->triggers_held(latched) ? MenuClick::held
                                                        : MenuClick::let_go;
        if (menu_click_ == MenuClick::held) {
            latched = controls_->without_triggers(latched);
        }
    }

    // A demo playing: its events, then its input instead of the player's.
    if (!demos_.before_playback_tick(latched)) {
        return;
    }

    // --fire-demo counts the ticks played, not the loop's: a mission screen or
    // a slow load before the first playing tick must not swallow the shots.
    if (options_.fire_demo && !demos_.playing() &&
        session().phase() == SessionPhase::Playing) {
        latched = controls_->with_fire_demo(latched, demo_ticks_++);
    }
    const weapons::WeaponInput weapon_input =
        watching ? weapons::WeaponInput()
                 : controls_->weapon_input(latched);

    demos_.before_recorded_tick();
    // Hidden for a map the tick enters: an exit (truck -> outside) or the
    // torpedo ride swaps the map behind the last game frame, as DOS does. A
    // mission's start, even one reached in a tick, shows it (open_mission).
    // The port loads the map on the next frame: enter_level reads the flag.
    const std::chrono::steady_clock::time_point ticking =
        std::chrono::steady_clock::now();
    const int entered = session().maps_entered();
    loading_.show(LoadingScreen::Show::hidden);
    try {
        controls_->tick(session(), latched, weapon_input);
    } catch (...) {
        loading_.show(LoadingScreen::Show::shown);
        throw;
    }
    if (session().maps_entered() == entered) {
        loading_.show(LoadingScreen::Show::shown);
    }
    frame_times_.tick(ms_since(ticking));
    demos_.after_recorded_tick(latched);
    demos_.after_playback_tick();

    tick_audio();

    const auto hud_zone = retroeng::Prof::zone(AppZones::hud_tick);
    hud().tick(GameSession::dt);
}

void AppHost::tick_audio() {
    const auto zone = retroeng::Prof::zone(AppZones::audio_update);
    engine_sound_.tick(context_->vehicles(), session(), context_->sounds());

    // The ears: a rocket's eye when riding one, else the soldier's.
    if (audio::SoundBank* sounds = context_->sounds()) {
        Vec3 ears = session().player().eye_position();
        if (const std::optional<weapons::RocketEye> eye =
                session().weapons().rocket_eye()) {
            ears = eye->eye;
        }
        sounds->set_listener(
            ears,
            player::PlayerController::direction(
                session().player().yaw, session().player().pitch),
            Vec3{0.0f, 1.0f, 0.0f});
    }
}

void AppHost::silence_engine_when_frozen() {
    // Every other game sound (3D loops, one-shots in flight) holds on its
    // paused bus and goes on where it stopped; the music and the menus'
    // sounds play on.
    if (context_ != nullptr) {
        if (audio::SoundBank* sounds = context_->sounds()) {
            sounds->set_paused(frozen());
        }
    }
    if (frozen()) {
        engine_sound_.silence();
    }
}

// ---- The loop's host ---------------------------------------------------------

bool AppHost::pump() {
    if (quit_ || (max_frames_ > 0 && frames_ >= max_frames_)) {
        return false;
    }
    // Split: the simulation waits for main to take its last frame, so it
    // never runs ahead of the screen (no busy loop, even pacing).
    if (frame_build_ != nullptr) {
        pacer_.wait(pace_limit);
    }
    if (!window_.pump_events(*input_)) {
        return false;
    }
    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();
    const float seconds =
        std::chrono::duration<float>(now - last_pump_).count();
    last_pump_ = now;
    frame_times_.add(static_cast<double>(seconds));
    dev_overlay_.pumped(now, presented_.load());
    if (std::optional<std::string> hitches = load_hitches_.frame(now)) {
        retroeng::Log::info("Level", *hitches);
    }
    // The editor's live edits may change what a frame build reads.
    if (editor_.linked()) {
        change_world(WorldChange::Map);
    }
    // The scripted run, the deathmatch's wire, the console, then the mode's
    // own keys and menus (AppHost.FrameMenus). The console has the frame
    // first: while it is open nothing else reads the keys or the mouse.
    if (menu_script_) {
        menu_script_->step();
    }
    net_.frame(seconds);
    editor_.frame(session(),
                  level_ == nullptr || dm() != nullptr
                      ? EditorPlaytest::Play::none
                      : EditorPlaytest::Play::map,
                  mods_);
    // The developer displays' keys work over everything (the console, the
    // menus, the title).
    dev_overlay_.keys(*input_);
    if (console_frame(seconds)) {
        return true;
    }
    if (mode_) {
        mode_->pump(*this, seconds);
    }
    return true;
}

bool AppHost::paused() { return window_.minimised(); }

void AppHost::wait() { window_.wait_events(10); }

bool AppHost::presented() {
    const bool shown = renderer_->presented();
    if (shown) {
        dev_overlay_.set_memory(renderer_->memory());
    }
    // Dropped frames count too: Vulkan gives a hidden window no swapchain, so
    // waiting for a presented one would never show it. The split loop runs
    // this on the simulation: main steps the splash there (run_loop).
    if (frame_build_ == nullptr) {
        splash_.presented(window_);
    }
    return shown;
}

}  // namespace skynet::app
