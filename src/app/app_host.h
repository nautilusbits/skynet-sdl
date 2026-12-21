#pragma once

// Port of SkyNet.App/AppHost.cs, the parts ported so far: the window, the
// renderer, the sound, the game's context, the map and the fixed loop,
// handing each frame's input, ticks and draw to the mode of the moment
// (AppMode). PlayMode is the campaign's play; the title and its menus follow
// with MenuSystem (docs/PORTING.md).
//
// The loop is the engine's FixedLoop (AppHost.Render.cs's frame): pump the
// window, run the mode's pump, run the ticks due and draw once. The frame is
// caught by the simulation (capture_frame) and drawn from the snapshot by the
// frame-build thread (build_frame), as in AppHost.Render.cs and
// AppHost.Threads.cs: on one thread (--threads single, and --capture), or on
// the split loop with main presenting the built frames.
//
// The host puts its parts together and keeps the order between them; a part
// with a state of its own is a class beside it:
//
//   StartSplash, LoadingScreen ......... what a load shows
//   IrradianceLoader, ReflectionLoader . the ENHANCED look's baked light
//   CampaignDemos, NetPlay (PlayHost) .. the demos and the deathmatch
//   DevOverlay, AutomapOverlay, ScopeInset, HitFlashView ... a frame's parts
//   DisplayState, StereoView, ModMounts, SoundFontChoice ... settings applied
//
//   app_host.cpp           the keys, the ticks and the loop's host
//   app_host_start.cpp     run()'s stages        _threads.cpp  the loops
//   app_host_menus.cpp     the menus' wiring     _commands.cpp, _view_commands.cpp
//   app_host_settings.cpp  the settings applied  _game.cpp     start, save, quit
//   app_host_level.cpp     a map entered         _capture.cpp, _build.cpp

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "retroeng/core/frame_build_thread.h"
#include "retroeng/core/frame_times.h"
#include "retroeng/core/load_hitches.h"
#include "retroeng/core/loop.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/renderer.h"

#include "app/automap_overlay.h"
#include "app/avatar_drawer.h"
#include "app/campaign_demos.h"
#include "app/data_check.h"
#include "app/demo_clock.h"
#include "app/dev_overlay.h"
#include "app/display_state.h"
#include "app/editor_playtest.h"
#include "app/engine_sound.h"
#include "app/frame_camera.h"
#include "app/present_pacer.h"
#include "app/frame_snapshot.h"
#include "app/hit_flash_view.h"
#include "app/irradiance_loader.h"
#include "app/loading_screen.h"
#include "app/menu_keyboard.h"
#include "app/mod_mounts.h"
#include "app/net_play.h"
#include "app/options.h"
#include "app/play_host.h"
#include "app/reflection_loader.h"
#include "app/scope_inset.h"
#include "app/sound_font_choice.h"
#include "app/start_splash.h"
#include "app/stereo_view.h"
#include "net/dm_run_options.h"
#include "settings/menu_settings.h"
#include "storage/data_root.h"

namespace retroeng {
class FrameCapture;
class LogRing;
}  // namespace retroeng
namespace retroeng::audio {
class AudioCapture;
class AudioDevice;
}  // namespace retroeng::audio
namespace retroeng::commands {
class CommandArgs;
class CommandHistory;
class CommandRegistry;
class DevConsole;
}  // namespace retroeng::commands
namespace retroeng::platform {
class Input;
class InputBindings;
}  // namespace retroeng::platform
namespace retroeng::render {
class ConsoleView;
}

namespace skynet::actors {
class EnemyRenderer;
}
namespace skynet::baking {
class BlockStore;
}
namespace skynet::campaign {
class CampaignControls;
class GameSession;
struct Pilot;
}  // namespace skynet::campaign
namespace skynet::enhanced {
class EnhancedEffects;
}
namespace skynet::formats {
class Briefing;
}
namespace skynet::hud {
class DmHud;
class EndBanner;
}  // namespace skynet::hud
namespace skynet::menu {
struct MenuContext;
class MenuEvents;
}  // namespace skynet::menu
namespace skynet::missions {
struct Mission;
}
namespace skynet::weapons {
class ViewModel;
}

namespace skynet::app {

class AppMode;
class GameContext;
class HudListener;
class MenuScript;
class MoviePlayer;
class ResourceChurn;

class AppHost final : public retroeng::LoopHost, private PlayHost {
public:
    /// The options decide the window, the data and the tools; run() opens the
    /// window and the game. `log` is the log's ring: the developer console's
    /// scrollback (it must outlive the host). `net_run`: --host / --join, a
    /// network deathmatch the window starts at once (AppHost.cs's netRun).
    AppHost(Options options, retroeng::LogRing& log,
            std::optional<net::DmRunOptions> net_run = std::nullopt);
    ~AppHost() override;

    AppHost(const AppHost&) = delete;
    AppHost& operator=(const AppHost&) = delete;

    /// Opens the window, the data, the blocks, the sound and the context, then
    /// runs the loop until the mode quits. The process's exit code.
    int run();

    // ---- What the modes drive ----------------------------------------------
    menu::MenuSystem& menu() const noexcept override { return *menu_; }
    /// The developer console (the console's commands and its scrollback).
    retroeng::commands::DevConsole& console() const noexcept { return *console_; }
    /// The network deathmatch running (or the network demo playing); null
    /// otherwise.
    net::DmGame* dm() const noexcept { return net_.game(); }
    /// A map is loaded (the deathmatch mode's own keys need one).
    bool has_level() const noexcept { return level_ != nullptr; }
    /// The game stands still under the title and before any map.
    bool frozen() const noexcept;

    /// One tick of the campaign's play (AppHost.Simulate): a demo playing's
    /// input or the recording of the player's, the controls, the HUD, the
    /// view-model and the audio's update. `watching`: a network demo, whose
    /// free camera flies on the keys and nothing else of the player's reaches
    /// the game.
    void simulate(const retroeng::TickInput& tick, bool watching = false);
    /// The game's keys with the menus shut (Esc opens the game menu, F6 / F7
    /// over a map), else the open menu fed this frame's input
    /// (AppHost.GameKeysOrMenu). The modes' own pumps call it.
    void game_keys_or_menu(float seconds);
    /// The deathmatch's keys (NetPlay::keys).
    bool net_keys();
    /// The game's sounds hold while it stands still (AppHost's
    /// SilenceEngineWhenFrozen): the paused bus and the engine loop.
    void silence_engine_when_frozen();
    /// One frame drawn and presented (AppHost.DrawFrame).
    void draw_frame(float alpha);

    // ---- LoopHost ----------------------------------------------------------
    bool pump() override;
    bool paused() override;
    void wait() override;
    bool presented() override;

private:
    // ---- PlayHost ----------------------------------------------------------
    campaign::GameSession& session() const noexcept override;
    formats::GameData& data() const noexcept override { return *data_; }
    hud::DosHud& hud() const noexcept override;
    campaign::CampaignControls& controls() noexcept override {
        return *controls_;
    }
    retroeng::commands::CommandRegistry& commands() const noexcept override {
        return *commands_;
    }
    retroeng::render::Renderer& renderer() const noexcept override {
        return *renderer_;
    }
    retroeng::FixedLoop* loop() const noexcept override { return loop_; }
    bool has_blocks() const noexcept override { return blocks_ != nullptr; }
    int presented_frames() const noexcept override { return presented_.load(); }
    void use_vsync(retroeng::render::VSync mode) override {
        display_.use_vsync(*renderer_, mode);
    }
    void enter_mode(RunMode mode) override;
    /// The menu closed onto the game: the input gathered under it is dropped (a
    /// click on RETURN does not fire), the clock owes nothing, the mouse looks
    /// again.
    void resume_game() override;
    void show_title() override;
    void show_network(NetRole role,
                      const std::optional<std::string>& toast) override;
    void quit_to_title() override;
    void quit() noexcept override { quit_ = true; }
    void stop_demos(const std::string& why) override;
    void free_avatars() override;

    weapons::ViewModel& view_model() const noexcept;

    // ---- run()'s stages (app_host_start.cpp) -------------------------------
    /// The player's file, with this run's command line over it.
    void load_settings();
    /// The game's data and the folders beside it; Missing or Cancelled: none.
    storage::DataFound open_game_data();
    /// The window, the splash and the renderer; false: no window.
    bool open_window();
    void start_renderer();
    /// A first start's DETAIL and HUD STYLE, guessed from the GPU.
    void guess_detail();
    void start_mods();
    void start_sound();
    /// The map blocks behind the session, the HUD's listener.
    void wire_session();
    void start_console();
    /// The console's commands, the demos' events and the deathmatch's guards.
    void wire_commands();
    /// The map, the demo, the network game or the title the run starts with;
    /// false (said on stderr): it does not start.
    bool start_game();
    bool start_net_run();
    bool start_recorded_run();
    /// --mission / --map at once.
    bool start_map_run();
    /// --pos / --yaw / --pitch in play (AppHost.SpawnPlayer).
    void place_player();
    /// --play-script in the window; false: it does not load.
    bool play_script();
    /// The loop to its end; its ticks.
    int loop_game();
    /// The exit's lines in the log.
    void log_exit();

    // ---- The menus (app_host_menus.cpp) ------------------------------------
    /// The events, the context and the settings the menus run on.
    void wire_menus();
    void wire_bindings();
    void wire_menu_events();
    menu::MenuContext menu_context();
    /// The MODS, network and save lists' part of it.
    void add_menu_lists(menu::MenuContext& context);
    void load_from_menu(int slot);
    /// The home data, and Future Shock's beside it.
    std::vector<DataFolder> data_folders() const;
    /// The movies' stage and the menus' movie moment.
    void wire_movies();
    void start_menu_script();

    // ---- The console (AppHost.Commands.cs) --------------------------------
    /// The app's own commands: the menus, saves, sound, HUD and window (the
    /// session's are SessionCommands).
    void register_app_commands();
    void register_game_commands();
    void register_workers_command();
    void register_save_commands();
    void register_rule_commands();
    void register_view_commands();
    void register_hud_commands();
    void register_style_commands();
    /// `renderer view`: sets or reports the renderer's debug view.
    std::string view_command(const retroeng::commands::CommandArgs& args);
    void register_music_command();
    void register_text_commands();
    void register_stats_command();
    /// `workers`'s line: the job pool's threads, asked or set.
    std::string workers_line(const std::optional<std::string>& asked);
    /// `music`'s line for a word that is no volume.
    std::string play_song(std::string song);
    /// The console's keys, before the game's and the menus': true when it had
    /// this frame's input.
    bool console_frame(float seconds);
    /// A console command started a map or a mission: the menus close and play
    /// goes on once the console is up.
    void console_started();

    // ---- The game: start, save, load, switch (app_host_game.cpp) ------------
    void set_mode(std::unique_ptr<AppMode> mode);
    /// The session's mission started (AppHost's SessionEvents.OnMissionStarted):
    /// the mission screen over the game, unless a script drives it.
    void open_mission(const missions::Mission& mission,
                      const formats::Briefing* briefing, bool restart);
    /// open_mission's screen once the won mission's movie is over.
    void show_mission(const missions::Mission& mission,
                      const formats::Briefing* briefing, bool restart);
    /// The session asks RESTART MISSION?, unless a script or a demo drives it.
    void offer_restart();
    void play_title_music();
    void restart_mission();
    void start_mission(formats::GameKind game, int number,
                       const campaign::Pilot& pilot);
    /// SAVE on a slot (or F6): the session written to the slot's file; false
    /// (and why, on the open menu's toast) when the game cannot be saved now or
    /// the file was not written.
    bool save_game(int slot);
    /// LOAD on a slot (or F7): the saved game restored and play resumed on its
    /// map; a slot that does not read leaves the game (or the title) as it was,
    /// with the reason on the toast or the status line.
    bool load_game(int slot);
    /// NEW GAME -> FUTURE SHOCK (and QUIT back to the title): the running
    /// game's map, sounds, art and session go, the other game's data opens and
    /// its context takes over. False (and nothing changed) when its data does
    /// not open.
    bool switch_game(formats::GameKind kind);
    /// The running game's map and its scene state go (a data set switch).
    void drop_level();
    /// The context of the data just opened; a game whose data breaks halfway:
    /// home again.
    void make_context(formats::GameKind kind);
    /// A title LOAD bar's save: its game, label and slot in that game.
    struct TitleSlot {
        formats::GameKind game = formats::GameKind::SkyNet;
        std::string label;
        int slot = 0;
    };
    /// The title's LOAD bar `slot` = page * 10 + bar: page 0 the home game's
    /// saves, page 1 Future Shock's (C# TitleMode). Nullopt when empty.
    std::optional<TitleSlot> title_slot(int slot) const;
    /// The session's block and mission lookups onto blocks_ (again, after a
    /// data set switch).
    void attach_blocks();
    /// The campaign's movies play in a player's own game only: never under a
    /// demo, a recording, a capture or a deathmatch.
    bool movies_allowed() const;

    // ---- A map entered (app_host_level.cpp) ---------------------------------
    /// Loads the session's map into a Level, releasing the previous map's GPU
    /// resources first (AppHost.EnterLevel).
    void enter_level();
    /// The old map's resources go; the new one's scope opens.
    void release_level();
    /// The level's score: the mission's own song, else the map type's.
    void play_level_music();
    ProbeScene probe_scene();

    // ---- The settings applied (app_host_settings.cpp) ------------------------
    /// The settings on the renderer, the session and the views (a subset of
    /// AppHost.ApplySettings).
    void apply_settings(const settings::MenuSettings& settings);
    void apply_to_session(const settings::MenuSettings& settings);
    void apply_hud_art(const settings::MenuSettings& settings);
    void apply_sound(const settings::MenuSettings& settings);
    /// The mods mounted for their textures and models (a map's entry), and the
    /// tables too (a game's start, a MODS change on the title).
    void apply_mods(bool tables);
    /// What apply_look makes: the renderer's look alone, or the map's too
    /// (its models, guns, pipelines).
    enum class LookScope { renderer, map };
    /// DISPLAY's LOOK on the map shown: the enhanced look's light (its preset
    /// and ENHANCED OPTIONS), gamma and anti-aliasing, the effects on the
    /// level and the weapon view, and the level's own scene state
    /// (AppHost.ApplyLook). The original look leaves the palette as it was.
    void apply_look(const settings::MenuSettings& settings,
                    LookScope scope = LookScope::map);
    /// The map's own part of it.
    void apply_map_look(const settings::MenuSettings& settings,
                        const std::optional<retroeng::render::Lighting>& lighting);
    void log_look(const settings::MenuSettings& settings,
                  const retroeng::render::Lighting& lighting);
    /// bind / unbind: the key binds and every action's keys into the settings
    /// file; the rest of the file as it is on disk.
    void save_key_binds();

    // ---- The frame (app_host_capture.cpp, app_host_build.cpp) ----------------
    /// The simulation's half of a frame: the bookkeeping and a copy of
    /// everything the frame draws, into `s` (AppHost.Render.cs's CaptureFrame).
    void capture_frame(FrameSnapshot& s, float alpha);
    /// The frame's animation clock (AppHost::AnimationMs).
    std::int64_t animation_ms() const;
    /// The map and what stands on it.
    void capture_world(FrameSnapshot& s, float alpha, const FrameCamera& camera);
    void capture_level(FrameSnapshot& s, float alpha);
    void capture_cockpit(FrameSnapshot& s, float alpha,
                         const FrameCamera& camera);
    /// The gun in hand and the panel (none while riding the torpedo).
    void capture_weapons(FrameSnapshot& s, float alpha);
    void capture_gun(FrameSnapshot& s);
    void capture_panel(FrameSnapshot& s);
    /// The flashes, the end banner and the deathmatch's read-outs.
    void capture_overlays(FrameSnapshot& s);
    void capture_net_hud(FrameSnapshot& s, const FrameCamera& camera);
    /// The enhanced look's point lights for a frame
    /// (AppHost.Render.cs's CaptureLights).
    void capture_lights(FrameSnapshot& s, const FrameCamera& camera);
    /// The frame's files: --screenshot, the console's and --capture's.
    void capture_shots(FrameSnapshot& s);
    void plot_frame(const FrameSnapshot& s);
    /// The mouse motion the next tick takes, for the drawn view (#51).
    retroeng::Vec2 pending_look() const;

    /// The build's half: everything drawn from `s`, then presented (BuildFrame).
    void build_frame(FrameSnapshot& s);
    void draw_world(FrameSnapshot& s);
    void draw_weapons(const FrameSnapshot& s);
    void draw_banner(const FrameSnapshot& s);
    /// Menus, the console, the touch controls or the resource churn are on
    /// screen: the frame draws them from live state, so the simulation waits
    /// for it (AppHost.Render.cs's LiveUi).
    bool live_ui();

    // ---- The loop's threads (AppHost.Threads.cs) ---------------------------
    /// The one free point: waits until no frame is being drawn, then moves
    /// `what`'s epoch, before the simulation frees or replaces what a frame
    /// build reads by reference (AppHost.Threads.cs's WaitForFrames).
    void change_world(WorldChange what);
    /// Runs the loop to its end on the threads asked for; rethrows what a
    /// thread threw (AppHost.Threads.cs's RunLoop).
    void run_loop(retroeng::FixedLoop& loop);
    /// The frame rate's line (in play only), into the log.
    void log_perf(double build_ms);
    /// A tick's sound: the vehicle's engine and the ears.
    void tick_audio();

    // ---- The automap's and the bakes' ends in the host -----------------------
    /// The automap's key with the menus shut: opens it on a campaign map being
    /// played. False when there is nothing to map.
    bool open_automap();
    /// A frame of the open automap; false when it is shut (the game's keys go
    /// on).
    bool automap_frame(float seconds);
    /// The window's events while a bake is waited for.
    IrradianceLoader::Wait poll_bake();
    LoadingCanvas loading_canvas() const;

    /// Whether the click that closed the last menu may still be held
    /// (simulate drops Fire and Throw until it is let go; #30).
    enum class MenuClick { let_go, held };
    MenuClick menu_click_ = MenuClick::let_go;

    /// What main.cpp found before the window: the command line, the data, the
    /// log, the mods.
    Options options_;
    retroeng::LogRing* log_ = nullptr;
    /// --host / --join: the deathmatch run() starts.
    std::optional<net::DmRunOptions> net_run_;

    // Opened by run(), in this order. The order also fixes destruction: the
    // context and the level go before the renderer, the data goes last.
    std::shared_ptr<formats::GameData> data_;
    /// The home data (the title's game): its folder and kind, and the other
    /// game's folder where the installer puts it (Future Shock, when the home
    /// game is SkyNET). SwitchGame reads them.
    std::string home_dir_;
    formats::GameKind home_game_ = formats::GameKind::SkyNet;
    std::optional<std::string> future_shock_dir_;
    retroeng::platform::Window window_;
    DisplayState display_{window_};
    std::unique_ptr<retroeng::render::Renderer> renderer_;
    StartSplash splash_;
    LoadingScreen loading_;
    DataPrint data_print_;
    IrradianceLoader irradiance_;
    ReflectionLoader reflections_{data_print_, loading_};
    /// The HUD's art set changed while a level's scope was open, so its GPU
    /// objects go with that scope and are made again after the release.
    bool hud_art_in_level_scope_ = false;
    /// The enhanced look's effects:
    /// declared after the renderer so they go before it.
    std::unique_ptr<enhanced::EnhancedEffects> effects_;
    /// --churn's worker; null without it.
    std::unique_ptr<ResourceChurn> churn_;
    std::unique_ptr<baking::BlockStore> blocks_;
    std::unique_ptr<retroeng::audio::AudioDevice> device_;
    /// --capture's frames and sound (AppHost.cs's capture/soundCapture): the
    /// frames saved one fixed step apart, and the mix pulled into audio.wav.
    /// Both go before the device, which the sound capture reads from.
    std::unique_ptr<retroeng::FrameCapture> capture_;
    std::unique_ptr<retroeng::audio::AudioCapture> sound_capture_;
    /// --camera-path's keys and the animation clock it starts from.
    std::optional<CameraPath> camera_path_;
    std::int64_t camera_path_start_ms_ = 0;
    std::unique_ptr<HudListener> listener_;
    std::unique_ptr<GameContext> context_;
    std::unique_ptr<campaign::CampaignControls> controls_;
    std::unique_ptr<retroeng::platform::Input> input_;
    std::unique_ptr<retroeng::commands::CommandRegistry> commands_;
    /// The console outlives the commands it runs; the view holds the renderer
    /// and the font it draws the console in.
    std::unique_ptr<retroeng::commands::CommandHistory> command_history_;
    std::unique_ptr<retroeng::commands::DevConsole> console_;
    std::unique_ptr<retroeng::render::ConsoleView> console_view_;
    /// The console font's line height (UiMetrics::console_pixel).
    int console_line_height_ = 0;
    DevOverlay dev_overlay_;
    /// The frames of the first seconds after a map is entered (LoadHitches).
    retroeng::devtools::LoadHitches load_hitches_;
    /// --editor-link's channel to SkyNetEdit.
    EditorPlaytest editor_;
    /// --far's clip for this run (the console's `far`).
    std::optional<float> far_override_;
    retroeng::devtools::FrameTimes frame_times_;

    DemoClock demo_clock_;
    CampaignDemos demos_;
    /// --fire-demo: the ticks played so far.
    int demo_ticks_ = 0;
    EngineSound engine_sound_;
    NetPlay net_;
    /// The deathmatch's read-outs (DmHud).
    std::unique_ptr<hud::DmHud> dm_hud_;

    // The menus outlive the input they read: bindings_ points at it. The
    // events outlive the system that calls them.
    settings::MenuSettings settings_;
    /// The shadows of the lighting AppHost last set (null: the original
    /// look), for the capture: the renderer's copy lives in the packet the
    /// frame build records, so the simulation must not read it.
    std::optional<retroeng::render::ShadowQuality> lit_shadows_;
    /// The settings file (beside the game); the command line overrides them for
    /// this run only.
    std::string settings_path_;
    /// The file held a DETAIL at the start: no first-start guess (a pick
    /// writes the file before the guess).
    bool detail_saved_ = false;
    ModMounts mods_;
    SoundFontChoice sound_font_;
    StereoView stereo_;
    std::unique_ptr<retroeng::platform::InputBindings> bindings_;
    /// The keys bound to console lines in play (bind / unbind).
    std::unique_ptr<retroeng::platform::KeyBinds> key_binds_;
    std::unique_ptr<menu::MenuEvents> menu_events_;
    AutomapOverlay automap_;
    /// The phone keyboard for the menus' text fields and the chat line.
    MenuKeyboard keyboard_;
    ScopeInset scope_;
    HitFlashView hit_flash_;
    /// The menus' movie screens call back into it.
    std::unique_ptr<MoviePlayer> movies_;
    std::unique_ptr<menu::MenuSystem> menu_;
    retroeng::FixedLoop* loop_ = nullptr;
    std::unique_ptr<MenuScript> menu_script_;
    /// The next frame's file (the console's and the script's).
    std::optional<std::string> pending_shot_;

    // The map: its GPU resources live in one scope, released when the next
    // map's load begins.
    std::unique_ptr<Level> level_;
    /// The live robots drawn through the engine's animated models (its meshes
    /// belong to the level's scope, so it goes before level_).
    std::unique_ptr<actors::EnemyRenderer> robot_renderer_;
    AvatarDrawer avatars_;
    /// DOS's end banner art (WELLDONE.IMG / FAILED.IMG), made on first draw.
    std::unique_ptr<hud::EndBanner> end_banner_;
    retroeng::render::Renderer::Scope level_scope_;
    bool level_scope_marked_ = false;
    int level_entry_ = -1;
    int north_degrees_ = 0;
    std::unordered_set<int> hidden_sprites_;

    /// The phases' counters a frame is caught and built under (before the
    /// frame build, which reads them until it stops).
    WorldGate world_gate_{[this] {
        if (frame_build_) {
            frame_build_->drain();
        }
    }};

    /// The single loop's frame, captured and drawn at once; the split loop's
    /// frame-build thread (null: single) and what draw_frame hands its capture.
    /// Declared after the level: a frame build still running must stop before
    /// the map it reads goes.
    FrameSnapshot solo_frame_;
    std::unique_ptr<retroeng::FrameBuildThread<FrameSnapshot>> frame_build_;
    /// The alpha draw_frame hands the capture (a member: no closure per
    /// frame).
    float capture_alpha_ = 0.0f;
    std::function<void(FrameSnapshot&)> capture_call_;

    /// The app mode of the moment: a deathmatch while one runs (its join screen
    /// too), the title with no map or under a menu that is not the game's, else
    /// the campaign's play.
    std::unique_ptr<AppMode> mode_;
    std::chrono::steady_clock::time_point started_;
    std::chrono::steady_clock::time_point last_pump_;
    bool quit_ = false;
    int frames_ = 0;
    int max_frames_ = 0;
    /// Frames presented (split: by main, so the build's drops are not
    /// counted), and the count and time at --frames' later half.
    std::atomic<int> presented_{0};
    /// Split: the simulation waits for main's take of its last frame, at most
    /// pace_limit (a frame main never takes: the build stopped).
    static constexpr std::chrono::milliseconds pace_limit{100};
    PresentPacer pacer_;
    int half_presented_ = 0;
    std::chrono::steady_clock::time_point half_time_{};
};

}  // namespace skynet::app
