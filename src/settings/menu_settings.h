#pragma once

// Port of SkyNet.Game/Menu/MenuSettings.cs: the settings the OPTIONS, DETAIL,
// CONTROLS, MOUSE, GAMEPAD, DISPLAY, ENHANCED OPTIONS and MODS screens change,
// the network screens' last choices, and the settings file.
//
// The file keeps the C# port's JSON layout key for key, so a port can be read
// by the same tools; only its name, folder and format marker are the C++ port's
// own (SkyNET-Cpp/skynet-cpp-settings.json), so the two ports' files never
// meet.

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/platform/display.h"
#include "retroeng/platform/gamepad_map.h"
#include "retroeng/platform/head_look.h"
#include "retroeng/platform/head_pose.h"
#include "retroeng/platform/key_binds.h"
#include "retroeng/render/gpu_backend.h"
#include "retroeng/render/render_style.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/screen_brightness.h"
#include "retroeng/render/shadow_cascades.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/stereo.h"
#include "retroeng/render/texture_filtering.h"
#include "gameplay/enemies/difficulty.h"
#include "audio/music_synth.h"
#include "gameplay/campaign/full_pickups.h"
#include "gameplay/enemies/robot_ai.h"
#include "gameplay/hud/crosshair_style.h"
#include "gameplay/hud/hud_layout.h"
#include "gameplay/hud/hud_state.h"
#include "gameplay/hud/ui_metrics.h"
#include "core/look.h"
#include "core/options.h"
#include "net/dm_protocol.h"
#include "core/hud_art_set.h"

namespace retroeng::platform {
class Bindings;
class Input;
}  // namespace retroeng::platform

namespace skynet::settings {

using retroeng::platform::AimCoupling;
using retroeng::platform::HeadTracking;
using retroeng::platform::PadSticks;
using retroeng::render::AntiAliasing;
using retroeng::render::AsciiColour;
using retroeng::render::LensProfile;
using retroeng::render::RenderStyle;
using retroeng::render::ScaleFilter;
using retroeng::render::ScreenBrightness;
using retroeng::render::ShadowQuality;
using retroeng::render::StereoLayout;
using retroeng::render::TextureFiltering;
using retroeng::render::VSync;

/// What the network screens remember (written when a game is hosted or joined):
/// the player's name and class, the host screen's fields (the Godot port's
/// defaults until the first game) and the last address joined. No password is
/// kept.
struct NetMenuSettings {
    static constexpr int default_max_players = 8;
    static constexpr int default_time = 20;
    static constexpr int default_frags = 20;
    static constexpr int default_bots = 3;
    static constexpr int default_bot_skill = 1;
    static constexpr int default_port = 27015;
    static constexpr int max_bots = 12;
    static constexpr int max_time = 180;
    static constexpr int max_frags = 99999;
    static constexpr int max_items = 99;

    /// The name the others see; empty: the new-game dialog's call sign or name.
    std::string name;
    bool terminator = false;
    /// DOS's avatar 1..13 (7 and 13 are the machines); 0: the class's first.
    int avatar = 0;
    /// The arena's map number; 0: NETLEVEL.PRS's first.
    int arena = 0;
    int max_players = default_max_players;
    int time_limit = default_time;
    /// The limit of the GOAL box.
    int frag_limit = default_frags;
    /// The GOAL chosen; nullopt: the arena's.
    std::optional<net::DmGoal> goal;
    /// CHEATS: the console's cheats work in a game hosted from the menu.
    bool cheats = false;
    /// DOS or BALANCED for a game hosted from the menu.
    net::DmClassRules classes = net::DmClassRules::Balanced;
    int bots = default_bots;
    /// 0 EASY, 1 NORMAL, 2 HARD.
    int bot_skill = default_bot_skill;
    int port = default_port;
    /// REPLENISH and the item counts as last set for `arena`; nullopt: the
    /// arena's own.
    std::optional<bool> replenish;
    std::optional<std::map<std::string, int>> items;
    /// The last address joined (host or ip[:port]).
    std::string address;
    /// The master server (host[:port]); empty by default.
    std::string master;
    /// The host screen's PUBLIC: announce a hosted game to `master`.
    bool public_game = false;
    bool dedicated = false;

    /// Whether `master` names a master server (host[:port]).
    static bool master_set(std::string_view master);

    NetMenuSettings clone() const { return *this; }
};

/// The settings the menus change.
struct MenuSettings {
    /// Volume steps of the SOUND and MUSIC bars (0 = silent).
    static constexpr int volume_steps = 16;

    /// RENDER DETAIL: the haze distance (Level::Detail).
    Detail detail = Detail::High;

    /// 0..volume_steps.
    int sound_volume = volume_steps;
    int music_volume = volume_steps * 3 / 4;
    bool reverse_stereo = false;

    /// DISPLAY's HUD ART: the 640 x 480 set (MDMDHRES.BSA) or DOS's 320 x 200
    /// art. The 640 x 480 set is the default (1.1.0); a file older than the
    /// settings' version 2 was saved with the DOS art and gets the hi-res set
    /// once.
    HudArtSet hud_art = HudArtSet::HiRes;

    /// DISPLAY's HUD STYLE.
    hud::HudStyle hud_style = hud::HudStyle::Classic;

    /// DISPLAY's CROSSHAIR on foot.
    hud::CrosshairStyle crosshair = hud::CrosshairStyle::Current;

    /// DISPLAY's UI SCALE: AUTO keeps text readable on small, dense screens
    /// (phones), 1X as the resolution gives.
    hud::UiScale ui_scale = hud::UiScale::Auto;

    enemies::DifficultyLevel difficulty = enemies::DifficultyLevel::Medium;

    /// ROBOT AI: DOS's robots (Classic) or smarter movement and fire
    /// (Improved, the default; the console's `robotai`, `--robot-ai`).
    enemies::RobotAi robot_ai = enemies::RobotAi::Improved;

    /// FULL PICKUPS: DOS's TAKE (the default) or LEAVE (campaign::
    /// FullPickups).
    campaign::FullPickups full_pickups = campaign::FullPickups::Take;

    /// GAMEPLAY's MUSIC: the port's synth (ORIGINAL, the default) or a .sf2
    /// (SOUNDFONT, issue #70).
    audio::MusicSynth music_synth = audio::MusicSynth::Original;

    /// GAMEPLAY's SOUNDFONT: the .sf2 MUSIC = SOUNDFONT plays (an
    /// audio::SoundFonts id); empty: the first found.
    std::string sound_font;

    /// The SkyNET folder the player picked (storage::DataRoot); empty: none.
    std::string data_root;

    /// The window's size when window_mode is Windowed.
    int window_width = default_window_width;
    int window_height = default_window_height;

    WindowMode window_mode = WindowMode::Windowed;

    /// The exclusive fullscreen size; 0 x 0: the desktop's own.
    int fullscreen_width = 0;
    int fullscreen_height = 0;

    /// The exclusive fullscreen size, nullopt for the desktop's.
    std::optional<retroeng::platform::Resolution> fullscreen_size() const;
    void set_fullscreen_size(
        std::optional<retroeng::platform::Resolution> size);

    retroeng::platform::Resolution window_size() const;
    void set_window_size(const retroeng::platform::Resolution& size);

    /// How frames meet the display's refresh (Renderer::VSync; the renderer
    /// falls back to a mode the window supports).
    VSync vsync = VSync::On;

    /// The 3D frame's share of the window in %, or Renderer::auto_scale.
    int render_scale =
#if defined(__ANDROID__)
        retroeng::render::Renderer::auto_scale;
#else
        retroeng::render::Renderer::full_scale;
#endif

    /// Brightness in % of the plain picture: the renderer's gamma x 100.
    int brightness = default_brightness;

    static constexpr int default_brightness = 100;
    static constexpr int min_brightness =
        static_cast<int>(retroeng::render::Renderer::min_gamma * 100.0f);
    static constexpr int max_brightness =
        static_cast<int>(retroeng::render::Renderer::max_gamma * 100.0f);
    static constexpr int brightness_step = 10;

    float gamma() const;

    /// ORIGINAL (DOS's palette look) or ENHANCED (the engine's lit pipeline).
    Look look = Look::Original;

    /// DISPLAY's RENDERER.
    RenderStyle style = RenderStyle::Default;

    /// DISPLAY's ASCII COLOUR.
    AsciiColour ascii_colour = AsciiColour::Source;

    /// ENHANCED OPTIONS' SHADOWS: off on Android (they multiply the draw
    /// calls by 2.5), High elsewhere.
    ShadowQuality shadows =
        default_shadows(retroeng::platform::os_info::current());

    static constexpr ShadowQuality default_shadows(retroeng::platform::Os os) {
        return os == retroeng::platform::Os::Android ? ShadowQuality::Off
                                                     : ShadowQuality::High;
    }

    /// ENHANCED OPTIONS' ANTI-ALIASING (the enhanced look only).
    AntiAliasing anti_aliasing = AntiAliasing::Fxaa;

    /// ENHANCED OPTIONS' LIGHTS: the most point lights gathered a frame.
    int light_budget = high_light_budget;

    static constexpr int low_light_budget = 64;
    static constexpr int high_light_budget = 256;

    /// ENHANCED OPTIONS' AMBIENT in %.
    int ambient = default_ambient;

    static constexpr int default_ambient = 100;
    static constexpr int min_ambient = 50;
    static constexpr int max_ambient = 200;
    static constexpr int ambient_step = 10;

    float ambient_scale() const;

    /// ENHANCED OPTIONS' AMBIENT OCCLUSION.
    bool ambient_occlusion = true;
    /// ENHANCED OPTIONS' GLOW.
    bool glow = true;
    /// ENHANCED OPTIONS' SURFACE RELIEF.
    ReliefLevel relief = ReliefLevel::Low;
    /// ENHANCED OPTIONS' PARTICLES.
    ParticleLevel particles = ParticleLevel::High;

    /// ENHANCED OPTIONS' TEXTURE FILTER: how lit and sprite draws filter their
    /// textures.
    TextureFiltering texture_filtering = TextureFiltering::Anisotropic16;

    /// ENHANCED OPTIONS' BLACK SKY: the night's fill and haze black (Future
    /// Shock's) in place of SkyNET's blue, in both games (#83).
    bool black_sky = false;

    /// How a frame below 100 % render scale is stretched: the original look's
    /// pixels stay sharp.
    ScaleFilter scale_filter() const {
        return look == Look::Enhanced ? ScaleFilter::Smooth : ScaleFilter::Sharp;
    }

    static constexpr int default_window_width = 1280;
    static constexpr int default_window_height = 720;
    /// The window sizes the settings file accepts.
    static constexpr int min_window_side = 320;
    static constexpr int max_window_side = 16384;

    /// The last new game's name and call sign; empty before the first.
    std::string player_name;
    std::string call_sign;

    /// The network screens' last choices.
    NetMenuSettings net;

    /// MODS: the user mods turned on, in load order (later wins).
    std::vector<std::string> mods;

    /// The HI-RES TEXTURES notice was shown and dismissed.
    bool hires_notice_seen = false;

    /// The unknown game data UNKNOWN GAME DATA no longer warns of (its
    /// IGNORE: DataNotice::key()); empty: none.
    std::string ignored_data;

    /// The FPS readout in the corner; a port-only aid.
    bool show_fps = false;

    /// The stereo output (off, sbs, sbsr, sbsfull, crossview, tab, tabr, int,
    /// intr, viewer); a port-only aid.
    std::string stereo = "off";

    /// The depth the HUD and menus show at in stereo (0: the convergence
    /// depth).
    int canvas_depth = 0;

    /// The phone viewer's lens (a preset, or custom with lens_k1 and lens_k2).
    std::string viewer = "generic";

    /// The custom lens's coefficients, in hundredths.
    int lens_k1 = 44;
    int lens_k2 = 16;

    /// The HUD's and menus' size in a viewer's eye, in percent (3D VIEW's HUD
    /// SIZE): small enough to stay inside the lens (the engine's 70% reached
    /// past it in a phone viewer).
    int hud_size = default_hud_size;
    /// How far the HUD and menus sit above a viewer's eye centre, in percent
    /// of its half-height (3D VIEW's HUD HEIGHT): the panel at the bottom sat
    /// too low in a headset.
    int hud_lift = default_hud_lift;

    static constexpr int default_hud_lift = 15;
    static constexpr int max_hud_lift = 30;
    static constexpr int default_hud_size = 60;
    static constexpr int min_hud_size = 30;
    static constexpr int max_hud_size = 100;

    /// What turns the head (3D VIEW's HEAD TRACKING): off, or the phone's
    /// gyroscope.
    HeadTracking head_tracking = HeadTracking::Off;
    /// Whether the head turns the aim too (3D VIEW's AIM: coupled), or looks
    /// on its own (decoupled).
    AimCoupling aim = AimCoupling::Coupled;
    /// The phone screen's brightness while the game shows (3D VIEW's
    /// BACKLIGHT).
    ScreenBrightness screen_brightness = ScreenBrightness::Auto;

    static constexpr int max_canvas_depth = 10000;
    static constexpr int max_lens_k = 200;

    /// The viewer's lens from `viewer` (custom: lens_k1, lens_k2).
    LensProfile lens() const;

    /// The stereo eyes' distance apart in world units.
    int stereo_separation = default_stereo_separation;
    /// The stereo convergence depth in world units.
    int stereo_depth = default_stereo_depth;

    static constexpr int default_stereo_separation = 3;
    static constexpr int max_stereo_separation = 40;
    static constexpr int default_stereo_depth = 200;
    static constexpr int min_stereo_depth = 10;
    static constexpr int max_stereo_depth = 10000;

    /// The debug overlay; a port-only aid.
    bool debug_overlay = false;

    /// The job pool's worker threads; auto_workers lets the engine pick, 0
    /// runs every job inline.
    int workers = auto_workers;

    static constexpr int auto_workers = -1;

    /// MOUSE's SENSITIVITY HORIZONTAL and VERTICAL as DOS keeps them: a
    /// divisor 1 (fastest) .. mouse_steps (DOS's slowest) .. mouse_slowest.
    int mouse_h = mouse_default;
    int mouse_v = mouse_default;
    /// MOUSE's REVERSE VERTICAL (CONTROLS.DAT +0x60 bit 0): moving the mouse
    /// forward looks down.
    bool mouse_invert_y = false;

    static constexpr int mouse_steps = 11;
    static constexpr int mouse_default = 3;
    /// The port's divisors past DOS's slowest, for high-dpi mice (#85): the bar
    /// shows them as parts of its first segment.
    static constexpr std::array<int, 6> mouse_slow{{14, 18, 24, 36, 48, 72}};
    static constexpr int mouse_slowest = mouse_slow.back();
    /// The bar's lowest step, the slowest divisor's.
    static constexpr int mouse_min_lit = 1 - static_cast<int>(mouse_slow.size());

    /// What the bar shows of a divisor: DOS's segments (1 .. mouse_steps), the
    /// slower ones' steps 0 .. mouse_min_lit.
    static int mouse_lit(int value);
    /// The divisor of a bar of `lit` segments (or a slower step).
    static int mouse_value(int lit);

    /// The look per mouse count against the default (DOS's gain is
    /// 4096 / value a mickey).
    float mouse_scale_x() const;
    float mouse_scale_y() const;

    /// GAMEPAD's LOOK SENSITIVITY across and up / down in %.
    int pad_h = default_pad_look;
    int pad_v = default_pad_look;

    static constexpr int default_pad_look = 100;
    static constexpr int min_pad_look = 25;
    static constexpr int max_pad_look = 300;
    static constexpr int pad_look_step = 25;

    /// GAMEPAD's INVERT Y: pushing the right stick up looks down.
    bool pad_invert_y = false;

    /// GAMEPAD's DEADZONE in % of the right stick's reach.
    int pad_dead_zone = default_pad_dead_zone;

    static constexpr int default_pad_dead_zone = 15;
    static constexpr int min_pad_dead_zone = 0;
    static constexpr int max_pad_dead_zone = 50;
    static constexpr int pad_dead_zone_step = 5;

    /// GAMEPAD's VIBRATION: the pad shakes when the soldier is hit (off at
    /// first: the port never shook before).
    bool pad_vibration = false;
    /// GAMEPAD BUTTONS' MOVE / LOOK: which stick walks; the other looks.
    PadSticks pad_sticks = PadSticks::LeftMoves;

    /// MOUSE's and GAMEPAD's look on `input`.
    void apply_look(retroeng::platform::Input& input) const;

    /// Action name -> its keys and mouse buttons.
    std::map<std::string, std::vector<std::string>> bindings;
    /// Action name -> its gamepad buttons ("A", "RT").
    std::map<std::string, std::vector<std::string>> pad_bindings;

    /// Key name -> the console line it runs in play (keybinds.h; any case).
    retroeng::platform::KeyBinds::Lines command_binds;

    /// CONTROLS' TOUCH LAYOUT: the moved on-screen controls
    /// (hud::TouchLayout), label -> place.
    std::map<std::string, std::string> touch_layout;

    float sound_gain() const;
    float music_gain() const;

    MenuSettings clone() const { return *this; }
};

/// Why a settings file was not written.
enum class SaveResult { Saved, ForeignFile, Failed };

/// The settings file of the C++ port: JSON in the user's application-data
/// folder, its own name and folder. The file carries `format`; a file at the
/// path without it belongs to someone else and is neither read nor overwritten.
class SettingsStore {
public:
    // The C++ port's own names (the C# port's are SkyNET-CSharp and
    // skynet-csharp-settings.json).
    static constexpr const char* file_name = "skynet-cpp-settings.json";
    static constexpr const char* format = "skynet-cpp-settings";
    static constexpr int version = 2;

    /// The settings file in user_folder().
    static std::string default_path();

    /// The app-data logs folder.
    static std::string log_folder();

    /// Copies the settings, the console history and the saves an older build
    /// kept in app_data_folder() into user_folder(), each only where the new
    /// place has none yet. Returns how many files were copied.
    static int copy_from_app_data();

    /// copy_from_app_data() from the folder `from` into `to` (the history
    /// into `to`'s cache).
    static int copy_from_app_data(const std::string& from,
                                  const std::string& to);

    /// Is the file at `path` ours (or absent)?
    static bool is_own_or_absent(const std::string& path);

    /// Whether the file at `path` (ours) holds a DETAIL; none: a first start,
    /// which guesses one (DetailGuess).
    static bool has_detail(const std::string& path);

    /// The settings at `path`; the defaults when it is absent, foreign or
    /// unreadable. A value out of range falls back to its default.
    static MenuSettings load(const std::string& path);

    /// Writes the settings through a temporary file; refuses to replace a file
    /// that is not ours.
    static SaveResult save(const MenuSettings& settings,
                           const std::string& path);

    /// A first run's file: every setting at its default and every action's
    /// keys and buttons from `bindings`, so all of it can be read and edited.
    /// False when a file is there already (left as it is) or cannot be
    /// written.
    static bool create_if_missing(
        const std::string& path,
        const retroeng::platform::Bindings& bindings);

    static std::string serialize(const MenuSettings& settings);

    /// For messages and tests: the settings text.
    static std::string text(const MenuSettings& settings);
};

}  // namespace skynet::settings
