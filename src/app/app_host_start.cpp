// AppHost.Run: the run's stages, from the settings to the loop's end.

#include "app/app_host.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <limits>
#include <utility>
#include <vector>

#include "retroeng/audio/audio_capture.h"
#include "retroeng/audio/audio_device.h"
#include "retroeng/core/command_history.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/dev_console.h"
#include "retroeng/core/frame_capture.h"
#include "retroeng/core/log.h"
#include "retroeng/core/loop.h"
#include "retroeng/platform/input.h"
#include "retroeng/platform/key_binds.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/gpu_backend.h"

#include "app/app_format.h"
#include "app/app_mode.h"
#include "app/app_modes.h"
#include "app/app_paths.h"
#include "app/app_tools.h"
#include "app/block_opening.h"
#include "app/game_context.h"
#include "app/hud_listener.h"
#include "app/movie_player.h"
#include "app/resource_churn.h"
#include "app/touch_places.h"
#include "assets/missions/mission_table.h"
#include "audio/sound_bank.h"
#include "audio/sound_fonts.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/play_script.h"
#include "gameplay/campaign/session_commands.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/player/player_start.h"
#include "net/dm_game.h"
#include "render/enhanced/enhanced_effects.h"
#include "ui/devtools/game_lines.h"
#include "ui/hud/dm_hud.h"
#include "ui/hud/dos_hud.h"
#include "ui/menu/detail_guess.h"
#include "ui/menu/menu_system.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

using campaign::CampaignControls;
using campaign::GameSession;
using campaign::PlayScript;
using retroeng::Log;
using retroeng::Vec3;
using retroeng::platform::Capture;
using retroeng::platform::Input;
using retroeng::render::Renderer;
using settings::MenuSettings;
using settings::SettingsStore;

#if defined(__ANDROID__)
constexpr bool on_android = true;
#else
constexpr bool on_android = false;
#endif

// No shared depth pre-pass by default (AppHost.cs's DefaultDepthSharing).
constexpr retroeng::render::DepthSharing default_depth_sharing =
    retroeng::render::DepthSharing::Off;

const char* detail_word(Detail detail) {
    return detail == Detail::Low ? "LOW"
                                 : detail == Detail::Medium ? "MED" : "HIGH";
}

}  // namespace

int AppHost::run() {
    load_settings();
    const storage::DataFound found = open_game_data();
    if (found.source == storage::DataSource::Cancelled) {
        // The player said no to the picker: nothing wrong.
        Log::info("App", "No SkyNET folder picked: quitting");
        return 0;
    }
    if (!data_) {
        // A GUI exe: logged and, for a player, a message box (C# Fatal).
        return AppTools::fatal(
            found.problem.empty() ? "No game data found in " + found.data_dir
                                  : found.problem,
            AppTools::can_ask(options_));
    }
    if (!open_window()) {
        return AppTools::fatal("Cannot open the window.",
                               AppTools::can_ask(options_));
    }
    start_renderer();
    start_mods();
    start_sound();
    wire_session();
    wire_menus();
    start_console();
    wire_commands();
    start_menu_script();
    if (!start_game()) {
        return 1;
    }

    const int ticks = loop_game();
    log_exit();
    std::printf("%d frames, %d ticks\n", frames_, ticks);
    return 0;
}

void AppHost::load_settings() {
    // The player's file, with this run's command line over it (--detail,
    // --difficulty, --look, --hud, --shadows, --aa, --renderer, --hires-hud).
    // The window's size and mode are read from them below.
    settings_path_ = SettingsStore::default_path();
    settings_ = SettingsStore::load(settings_path_);
    detail_saved_ = SettingsStore::has_detail(settings_path_);
    if (options_.detail) {
        settings_.detail = *options_.detail;
    }
    if (options_.difficulty) {
        settings_.difficulty = *options_.difficulty;
    }
    if (options_.robot_ai) {
        settings_.robot_ai = *options_.robot_ai;
    }
    if (options_.look) {
        settings_.look = *options_.look;
    }
    if (options_.hud_style) {
        settings_.hud_style = *options_.hud_style;
    }
    if (options_.style) {
        settings_.style = *options_.style;
    }
    if (options_.shadows) {
        settings_.shadows = *options_.shadows;
    }
    if (options_.anti_aliasing) {
        settings_.anti_aliasing = *options_.anti_aliasing;
    }
    if (options_.hires_hud) {
        settings_.hud_art = HudArtSet::HiRes;
    }
}

storage::DataFound AppHost::open_game_data() {
    // Opened before the window and the device so the start-up splash has the
    // title art while they load.
    const storage::DataFound found = find_data(options_, settings_.data_root);
    if (found.data_dir.empty()) {
        return found;
    }
    data_ = formats::GameData::open(found.data_dir);
    if (!data_) {
        return found;
    }

    // A pick is kept for the next start (Android's StorageChoice).
    // The rest of the file stays as on disk.
    if (found.source == storage::DataSource::Picked) {
        settings_.data_root = found.root;
        MenuSettings stored = SettingsStore::load(settings_path_);
        stored.data_root = found.root;
        SettingsStore::save(stored, settings_path_);
        Log::info("App", "SkyNET folder picked: " + found.root);
    }

    std::printf("data: %s (%s)\n", data_->dir().c_str(),
                data_->map_archive().c_str());
    // The title's game stays the home data; the other game's folder (DOS
    // SKYNET.EXE plays Future Shock from inside SkyNET) is where the installer
    // put it.
    home_dir_ = data_->dir();
    home_game_ = data_->game();
    future_shock_dir_ =
        home_game_ == formats::GameKind::SkyNet
            ? formats::GameDataLocator::other_game_dir(home_dir_)
            : std::nullopt;
    return found;
}

bool AppHost::open_window() {
    // A shown window off Android, and not a capture (its frames count): it
    // waits hidden behind the splash until frames land.
    const bool uses_splash =
        !options_.offscreen && !options_.capture && !on_android;
    const retroeng::platform::Visibility visibility =
        options_.offscreen
            ? retroeng::platform::Visibility::Hidden
            : uses_splash ? retroeng::platform::Visibility::Deferred
                          : retroeng::platform::Visibility::Shown;
    if (!display_.open(options_, settings_, visibility)) {
        return false;
    }

    // While the device, the shaders and the map load; the main window is shown
    // once frames land and the splash closes after it.
    if (uses_splash) {
        splash_.open(*data_, window_);
    }
    return true;
}

void AppHost::start_renderer() {
    renderer_ =
        std::make_unique<Renderer>(window_, options_.gpu, options_.gpu_debug);
    // .3D faces wind counter-clockwise seen from their visible side; DOS culls
    // the back (AppHost.cs). Without this the default (clockwise) culls the
    // fronts: objects show their insides and their faces are lit inverted.
    renderer_->set_front_face(retroeng::render::Winding::CounterClockwise);
    // No shared depth pre-pass: about as fast here, and AMD drivers place
    // vertices differently in the two passes, which hid robots
    // (--depth-sharing overrides; no setting).
    renderer_->set_depth_sharing(
        options_.depth_sharing.value_or(default_depth_sharing));
    {
        const retroeng::render::GpuInfo& gpu = renderer_->gpu();
        Log::info("Render", "GPU: " + gpu.device + " on " +
                                std::string(retroeng::render::gpu_backends::name(
                                    gpu.backend)) +
                                ", driver " + gpu.driver_version);
    }
    guess_detail();
    // The deathmatch's read-outs over the view (DmHud).
    dm_hud_ = std::make_unique<hud::DmHud>(*renderer_);
    // The enhanced look's effects exist from the start.
    effects_ = std::make_unique<enhanced::EnhancedEffects>();
    // --churn: a worker makes and destroys resources while main presents.
    if (options_.churn) {
        churn_ = ResourceChurn::start(*renderer_);
    }
    display_.start_renderer(*renderer_, options_, settings_);
}

void AppHost::guess_detail() {
    // A first start (no DETAIL saved, none asked): guessed from the GPU; phones
    // get LOW. A phone's first start also gets the MODERN HUD (the panel's text
    // is too small there); the file writes DETAIL and HUD STYLE together, so no
    // DETAIL means no HUD STYLE saved either (AppHost.cs).
    if (options_.detail || detail_saved_) {
        return;
    }

    settings_.detail = on_android
                           ? Detail::Low
                           : menu::DetailGuess::pick(renderer_->gpu().device);
    Log::info("Render", std::string("DETAIL ") +
                            detail_word(settings_.detail) +
                            " (first start, guessed from the GPU)");
    if (on_android && !options_.hud_style) {
        settings_.hud_style = hud::HudStyle::Modern;
    }
}

void AppHost::start_mods() {
    mods_.start(options_);
    sound_font_.set_folder(
        (executable_folder() / audio::SoundFonts::folder).u8string());
    apply_mods(true);
    splash_.status("Loading data...");
}

void AppHost::start_sound() {
    // GameContext owns what belongs to this data folder: the sound bank and
    // the score, the session, the weapon art and view-model, the vehicles and
    // cockpit, the panel, the menu art and the save slots.
    // --capture: the frames saved and the mix pulled into audio.wav beside
    // them, no device (AppHost.cs). Offscreen or not, a capture's sound is its
    // file: the mixer's only consumer then.
    if (options_.capture) {
        capture_ = std::make_unique<retroeng::FrameCapture>(
            *options_.capture, options_.capture_fps);
        device_ = std::make_unique<retroeng::audio::AudioDevice>(
            retroeng::audio::Output::Muted);
        sound_capture_ = std::make_unique<retroeng::audio::AudioCapture>(
            capture_->dir() + "/audio.wav", device_->mixer(), capture_->fps());
    } else if (!options_.no_sound) {
        device_ = std::make_unique<retroeng::audio::AudioDevice>(
            retroeng::audio::Output::Speakers);
    }
    context_ = GameContext::create(*data_, *renderer_,
                                   device_ ? &device_->mixer() : nullptr,
                                   settings_.hud_art);
    Log::info("Audio",
              std::string(device_ && device_->is_open() ? "device open"
                                                        : "muted") +
                  "; effects " +
                  (context_->sounds() != nullptr
                       ? audio::SoundBank::archive
                       : "missing"));
    // Made before the map blocks: a loading frame pumps the window's events
    // into the input.
    CampaignControls created = CampaignControls::create();
    controls_ = std::make_unique<CampaignControls>(std::move(created));
    input_ = std::make_unique<Input>(&controls_->actions);
}

void AppHost::wire_session() {
    // The system mod (cache/<dataset>/) holds a baked block per map; the
    // missing and stale ones are baked first, then the mods folder is mounted
    // over the data. A folder that cannot be written leaves the raw files in
    // use.
    // After the context, as C#: its menu art paints "PREPARING GAME DATA
    // n/N" over the title when no splash is up (--offscreen, --capture).
    splash_.status("Checking the map blocks...");
    blocks_ = open_blocks(*data_, mods_.folder(), loading_);

    GameSession& game = context_->session();
    // The nav cache before the first map: --playdemo and --timedemo start
    // theirs before the loop applies the settings.
    game.map_robots().set_nav_cache_folder(
        (executable_folder() / "cache").u8string());
    if (device_ && context_->sounds() == nullptr) {
        std::fprintf(stderr, "no MDMDSFXS.BSA: playing without sound\n");
    }
    // A level's baked block (LevelCollision too) and a mission's file, both
    // through the mounted mods; null builds the map from the raw files.
    attach_blocks();
    // The on-screen buttons where TOUCH LAYOUT put them (again on each save).
    TouchPlaces::apply(settings_, *controls_, window_);

    listener_ = std::make_unique<HudListener>();
    listener_->hud = &context_->hud();
    listener_->started = [this](const missions::Mission& mission,
                                const formats::Briefing* briefing,
                                bool restart) {
        open_mission(mission, briefing, restart);
    };
    listener_->restart = [this] { offer_restart(); };
    // A won mission's movie waits for the next start; the campaign's end
    // plays the last one, then CREDITS (Future Shock: END).
    listener_->completed = [this](const missions::Mission& done) {
        movies_->won(done);
    };
    listener_->campaign_over = [this] { movies_->campaign_end(); };
    game.set_listener(listener_.get());
}

void AppHost::start_console() {
    // The log's ring and the commands' output in the console (its scrollback);
    // its history outlives the run when the game's folder can be written. It
    // draws in the HUD's text font, which apply_settings() keeps in step with
    // the art set.
    command_history_ =
        options_.offscreen
            ? std::make_unique<retroeng::commands::CommandHistory>()
            : std::make_unique<retroeng::commands::CommandHistory>(
                  AppTools::console_history_path(settings_path_));
    commands_ = std::make_unique<retroeng::commands::CommandRegistry>();
    console_ = std::make_unique<retroeng::commands::DevConsole>(
        *commands_, *command_history_, *log_);
    dev_overlay_.start();
}

void AppHost::wire_commands() {
    // The session's commands (maps, missions, the cheats, the kit) and, while
    // a demo records, the ones that change the game kept as its events.
    campaign::SessionCommands::register_commands(
        *commands_, [this]() -> GameSession& { return session(); },
        [this] { console_started(); });
    commands_->executed =
        [this](const retroeng::commands::Command& command,
               const std::vector<std::string>& words) {
            demos_.record_command(command, words);
        };
    register_app_commands();
    movies_->register_command(*commands_, *console_);
    retroeng::platform::KeyBinds::register_commands(*commands_, *key_binds_);
    key_binds_->changed = [this] { save_key_binds(); };
    dev_overlay_.register_commands(*commands_);

    // The deathmatch: the session on the arena (the host's at once, a
    // client's on the welcome). The console's session-changing and cheat
    // commands refuse while it runs.
    net::DmCommands::guard(*commands_, [this] { return dm() != nullptr; },
                           [this] {
                               return dm() != nullptr &&
                                      dm()->settings().cheats;
                           });
}

bool AppHost::start_game() {
    // --playdemo and --record start a game of their own; --mission / --map
    // start at once; a run without them opens the title (AppHost.Run's last
    // else).
    if (net_run_) {
        if (!start_net_run()) {
            return false;
        }
    } else if (options_.play_demo) {
        if (const std::optional<std::string> error = demos_.start_playback(
                *options_.play_demo,
                options_.time_demo ? CampaignDemos::Pace::timed
                                   : CampaignDemos::Pace::real_time)) {
            std::fprintf(stderr, "%s\n", error->c_str());
            return false;
        }
        demo_clock_.quits = options_.time_demo;
    } else if (options_.record) {
        if (!start_recorded_run()) {
            return false;
        }
    } else if (options_.mission || options_.map || options_.play_script) {
        if (!start_map_run()) {
            return false;
        }
    } else {
        set_mode(make_title_mode());
        menu_->open_title();
        play_title_music();
        movies_->play_opening();
    }

    // --console: the console opens and its lines run once (the commands may
    // start a game of their own, as typed ones do).
    if (options_.console) {
        console_->open();
        for (const std::string& line : console_->run(*options_.console)) {
            std::printf("%s\n", line.c_str());
        }
    }

    // A deathmatch in the window takes the mouse once no menu or console is
    // up (AppHost.Run's own capture, the modes' ResumeGame).
    if (!options_.offscreen && dm() != nullptr && !menu_->is_open() &&
        !(console_ && console_->is_open())) {
        window_.capture_mouse(Capture::On);
    }
    return true;
}

bool AppHost::start_net_run() {
    // --host / --join: the deathmatch before anything else (AppHost.Run's
    // netRun). A recording of it (--record) is a network demo of what the
    // server sends.
    std::optional<std::string> error =
        net_.start(*net_run_, NetPlay::From::command_line);
    if (!error && options_.record) {
        error = demos_.record_net(*options_.record);
    }
    if (error) {
        std::fprintf(stderr, "%s\n", error->c_str());
    }
    return !error;
}

bool AppHost::start_recorded_run() {
    GameSession& game = session();
    // --mission N from its first map; --map N in the mission of its
    // decade (a side map of it, or a loose map with no mission).
    std::optional<int> number;
    std::optional<int> side;
    if (options_.mission) {
        number = *options_.mission;
    } else if (const std::optional<missions::Mission>
                   mission = game.table().for_map(options_.map_or_default())) {
        number = mission->number;
        if (mission->start_map != options_.map_or_default()) {
            side = options_.map_or_default();
        }
    } else {
        number = 0;
        side = options_.map_or_default();
    }
    if (const std::optional<std::string> error =
            demos_.start_recording(*options_.record, number, side)) {
        std::fprintf(stderr, "%s\n", error->c_str());
        return false;
    }
    return true;
}

bool AppHost::start_map_run() {
    GameSession& game = session();
    splash_.status("Loading the mission...");
    if (options_.mission) {
        const std::optional<missions::Mission> mission =
            game.table().by_number(*options_.mission);
        if (!mission) {
            std::fprintf(stderr, "no mission %d in the table\n",
                         *options_.mission);
            return false;
        }
        game.start_mission(*mission);
    } else {
        game.start_at(options_.map_or_default());
    }
    if (game.map_file() == nullptr) {
        std::fprintf(stderr,
                     "MAP.%03d is not in the data or does not parse\n",
                     game.map_number());
        return false;
    }
    set_mode(make_play_mode());

    // The level is built now, as the C# port's StartAt does before
    // SpawnPlayer: entering a map tunes the soldier's view (AppHost's
    // enter_level -> Vehicles.MapEntered -> VehicleController::enter(Foot)
    // resets the pitch), so --pos/--yaw/--pitch and a script's look must
    // come after it or they are undone.
    if (level_ == nullptr) {
        enter_level();
    }

    if (options_.position || options_.yaw || options_.pitch) {
        place_player();
    }

    // The fly-through starts with the map's first frame.
    if (options_.camera_path) {
        try {
            camera_path_ = CameraPath::load(*options_.camera_path);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            return false;
        }
        camera_path_start_ms_ = animation_ms();
    }
    if (!options_.offscreen) {
        window_.capture_mouse(Capture::On);
    }

    return !options_.play_script || play_script();
}

void AppHost::place_player() {
    GameSession& game = session();
    // The eye there, in noclip; without --pos the map's start lifted clear.
    const PlayerStartPosition start =
        PlayerStart::find(*game.map_file(), game.wld());
    Vec3 feet = start.feet;
    if (options_.position) {
        feet = *options_.position -
               Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
    } else {
        feet = PlayerStart::clear(game.world(), game.player().body(), feet);
    }
    const float degrees = 3.14159265358979323846f / 180.0f;
    const float yaw = options_.yaw ? *options_.yaw * degrees : start.yaw;
    game.player().spawn(feet, yaw);
    game.player().pitch = options_.pitch.value_or(0.0f) * degrees;
    game.player().noclip = options_.position.has_value();
}

bool AppHost::play_script() {
    // A scripted run in the window: play it through, then show where it
    // ended (a screenshot, --frames).
    try {
        const PlayScript script = PlayScript::load(*options_.play_script);
        const std::vector<std::string> failures = script.run(
            session(), [](const std::string& line) {
                Log::info("Script", line);
            });
        if (failures.empty()) {
            Log::info("Script", "Script: every check held");
        } else {
            std::string text = "Script: " +
                               std::to_string(failures.size()) +
                               " failed";
            for (const std::string& failure : failures) {
                text += "\n" + failure;
            }
            Log::info("Script", text);
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "the play script does not load (%s)\n",
                     error.what());
        return false;
    }
    return true;
}

int AppHost::loop_game() {
    // Options keeps int's maximum for "no limit"; the loop host reads 0 as it.
    max_frames_ = options_.frames == std::numeric_limits<int>::max()
                      ? 0
                      : std::max(0, options_.frames);
    // The split loop's frame build (AppHost's FrameCallback): it draws each
    // frame from its snapshot while the simulation runs the next ticks.
    if (options_.threads == LoopThreads::Split) {
        frame_build_ =
            std::make_unique<retroeng::FrameBuildThread<FrameSnapshot>>(
                2, [] { return std::make_unique<FrameSnapshot>(); },
                [this](FrameSnapshot& s) { build_frame(s); });
    }
    apply_settings(settings_);

    const auto simulate = [this](const retroeng::TickInput& tick, int number) {
        mode_->tick(*this, tick, number);
    };
    const auto render = [this](float alpha) { mode_->render(*this, alpha); };

    // A capture drives the clock: each frame one fixed step of 1/fps s
    // whatever the wall clock says (AppHost.cs).
    retroeng::FixedLoop loop(
        *input_, simulate, render,
        static_cast<double>(GameSession::ticks_per_second),
        /*max_steps_per_frame=*/8,
        /*max_frame_seconds=*/0.25,
        capture_ ? retroeng::FixedLoop::ClockFn(
                       [this]() { return capture_->timestamp(); })
                 : retroeng::FixedLoop::ClockFn(),
        capture_ ? retroeng::FrameCapture::clock_frequency() : 0);
    loop_ = &loop;
    demos_.loop_started();

    started_ = std::chrono::steady_clock::now();
    last_pump_ = started_;
    run_loop(loop);
    loop_ = nullptr;
    return loop.tick();
}

void AppHost::log_exit() {
    // A capture's sound file gets its header sizes and closes; both parts are
    // counted as AppHost.cs does.
    if (capture_) {
        if (sound_capture_) {
            sound_capture_->dispose();
        }
        Log::info("App", "Capture: " + std::to_string(capture_->taken()) +
                             " frames at " + std::to_string(capture_->fps()) +
                             " fps and " +
                             (sound_capture_ ? std::to_string(
                                                   sound_capture_->written())
                                             : std::string("0")) +
                             " sound frames at " +
                             std::to_string(device_->mixer().sample_rate()) +
                             " Hz in " + capture_->dir());
    }

    // A recording is written as the game ends.
    stop_demos("the game ended");

    const retroeng::render::RenderStats stats = renderer_->stats();
    char summary[192];
    std::snprintf(summary, sizeof summary,
                  "Last frame: %d draw calls, %d triangles; %d frames, "
                  "%.3f ms per frame, %.3f ms present (means of the later "
                  "half)",
                  stats.draw_calls, stats.triangles, frames_,
                  frame_times_.steady_ms(),
                  renderer_->present_milliseconds());
    Log::info("App", summary);
    Log::info("App", devtools::GameLines::passes(stats));

    // --frames' real rate: the frames presented over the later half (split
    // mode builds and presents apart from the frames caught).
    if (max_frames_ > 0 &&
        half_time_ != std::chrono::steady_clock::time_point{}) {
        const int shown = presented_.load() - half_presented_;
        const double seconds = seconds_since(half_time_);
        std::snprintf(summary, sizeof summary,
                      "Presented: %d frames in %.2f s = %.1f fps, %.3f ms "
                      "per frame (the later half)",
                      shown, seconds, shown / std::max(seconds, 1e-6),
                      1000.0 * seconds / std::max(shown, 1));
        Log::info("App", summary);
    }
}

}  // namespace skynet::app
