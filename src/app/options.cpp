// Port of SkyNet.App/Options.cs.

#include "app/options.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

#include "ui/menu/view_styles.h"

namespace skynet::app {
namespace {

using retroeng::FrameCapture;

[[noreturn]] void bad(const std::string& message) {
    throw std::invalid_argument(message);
}

std::string trimmed(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string lowered(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

int parse_int(const std::optional<std::string>& value, const char* missing) {
    if (!value) {
        bad(missing);
    }
    const std::string text = trimmed(*value);
    try {
        std::size_t used = 0;
        const long long number = std::stoll(text, &used);
        if (used != text.size() ||
            number < std::numeric_limits<int>::min() ||
            number > std::numeric_limits<int>::max()) {
            bad("the number is out of range");
        }
        return static_cast<int>(number);
    } catch (const std::invalid_argument&) {
        bad("a whole number is needed, not '" + text + "'");
    } catch (const std::out_of_range&) {
        bad("the number is out of range");
    }
}

float parse_float(const std::optional<std::string>& value,
                  const char* missing) {
    if (!value) {
        bad(missing);
    }
    const std::string text = trimmed(*value);
    try {
        std::size_t used = 0;
        const float number = std::stof(text, &used);
        if (used != text.size()) {
            bad("a number is needed, not '" + text + "'");
        }
        return number;
    } catch (const std::invalid_argument&) {
        bad("a number is needed, not '" + text + "'");
    } catch (const std::out_of_range&) {
        bad("the number is out of range");
    }
}

/// --capture-fps's value; the message names the option.
int parse_capture_fps(const std::string& value) {
    try {
        return FrameCapture::parse_fps(value);
    } catch (const std::invalid_argument&) {
        bad("--capture-fps takes " + std::to_string(FrameCapture::min_fps) +
            " to " + std::to_string(FrameCapture::max_fps));
    }
}

/// --capture-frames's value; the message names the option.
int parse_capture_frames(const std::string& value) {
    try {
        return FrameCapture::parse_frames(value);
    } catch (const std::invalid_argument&) {
        bad("--capture-frames takes a positive number");
    }
}

std::vector<float> parse_floats(const std::string& text, std::size_t count,
                                const char* missing) {
    std::vector<float> values;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::string part =
            comma == std::string::npos ? text.substr(start)
                                       : text.substr(start, comma - start);
        values.push_back(parse_float(part, missing));
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    if (values.size() < count) {
        bad("the point needs its coordinates");
    }
    return values;
}

/// An address --bind accepts: an IPv4 dotted quad, or text with colons (IPv6).
bool is_address(const std::string& text) {
    if (text.find(':') != std::string::npos) {
        for (const char c : text) {
            const bool digit = c >= '0' && c <= '9';
            const bool hex = (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            if (!digit && !hex && c != ':' && c != '.') {
                return false;
            }
        }
        return true;
    }

    int parts = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t dot = text.find('.', start);
        const std::string part =
            dot == std::string::npos ? text.substr(start)
                                     : text.substr(start, dot - start);
        if (part.empty() || part.size() > 3) {
            return false;
        }
        int number = 0;
        for (const char c : part) {
            if (c < '0' || c > '9') {
                return false;
            }
            number = number * 10 + (c - '0');
        }
        if (number > 255) {
            return false;
        }
        ++parts;
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    return parts == 4;
}

const std::string& need(const std::optional<std::string>& value,
                        const char* missing) {
    if (!value) {
        bad(missing);
    }
    return *value;
}

int window_side(const std::optional<std::string>& value) {
    const int side = parse_int(value, "--width / --height need a number of pixels");
    if (side < settings::MenuSettings::min_window_side ||
        side > settings::MenuSettings::max_window_side) {
        bad("a window side is " +
            std::to_string(settings::MenuSettings::min_window_side) + " to " +
            std::to_string(settings::MenuSettings::max_window_side) +
            " pixels");
    }
    return side;
}

std::optional<retroeng::platform::HeadTracking> head_tracking(
    const std::optional<std::string>& value) {
    const std::string word = lowered(need(value, "--head needs off, gyro or scripted"));
    if (word == "off") {
        return retroeng::platform::HeadTracking::Off;
    }
    if (word == "gyro") {
        return retroeng::platform::HeadTracking::Gyro;
    }
    if (word == "scripted") {
        return retroeng::platform::HeadTracking::Scripted;
    }
    bad("--head takes off, gyro, scripted");
}

std::optional<retroeng::platform::AimCoupling> aim_coupling(
    const std::optional<std::string>& value) {
    const std::string word =
        lowered(need(value, "--aim needs coupled or decoupled"));
    if (word == "coupled") {
        return retroeng::platform::AimCoupling::Coupled;
    }
    if (word == "decoupled") {
        return retroeng::platform::AimCoupling::Decoupled;
    }
    bad("--aim takes coupled, decoupled");
}

std::string stereo_names() {
    std::string names;
    for (const std::string_view name :
         retroeng::render::StereoOutput::names()) {
        if (!names.empty()) {
            names += ", ";
        }
        names += std::string(name);
    }
    return names;
}

bool is_offscreen_environment() {
    const char* value = std::getenv("SKYNET_OFFSCREEN");
    return value != nullptr && std::string_view(value) == "1";
}

}  // namespace

const char* Options::help() {
    return R"HELP(SkyNet - SkyNET and Future Shock
Usage: SkyNet [arguments]

   --data <dir>        the game's data folder or the SkyNET folder holding gamedata (else
                       SKYNET_DATA, else gamedata beside the game, else the folder picked before,
                       else the game asks for it)
   --pick-data         asks for the SkyNET folder again and remembers the new one
   --mod <name>[,name] mods beside the exe, in load order (later wins): mods/<name>/tables/<table>.json
                       replaces a shipped table; textures/ and models/ (folder or <name>.zip) change
                       the ENHANCED look. For this run only: it stands in for the
                       MODS screen's list (the settings), which it leaves as it is
   --no-mods           no user mods this run, whatever the MODS screen's list says
   --mission N         starts mission N of the mission table (its mission screen, its first map)
   --map N             starts on MAP.NNN, in the mission of its decade
   --no-briefing       no mission screen at a mission start
   --mods-dir <folder> the mods folder (default: mods beside the exe; SkyNetEdit's play-test passes its own)
   --editor-link <port> SkyNetEdit's play-test channel (127.0.0.1 UDP): its reloads rebuild the map in play
   --bind IP           a network game started from the menus serves (and answers the LAN
                       browser) on this address only (checks: 127.0.0.1)
   --master HOST:PORT  the master server of the join screen's INTERNET tab and of PUBLIC games for
                       this run (else the settings' net.master, else masters.txt beside the exe;
                       docs/multiplayer.md "Master server")
   --dedicated --config server.json   a dedicated server: no window, GPU or sound (SDL is never
                       loaded), the log on stdout and in the config's log file, commands on stdin
                       (docs/command-line.md "Dedicated server"); --password-hash TEXT prints a
                       password_sha256 for the config
   --menu-script "steps"   drives the menus for checks, one step a frame, ';' between steps:
                       up/down/left/right/accept/back (menu keys), esc (the Esc key), select ID
                       (highlight a menu item), wait N (frames), sleep MS (wall-clock milliseconds),
                       shot file.bmp, print, die (the
                       soldier dies: MISSION FAILED, then RESTART MISSION?), key NAME (a game
                       action by name, "Quick save" / "Quick load"), hold NAME / release NAME (a game
                       action held down across frames, "Turn left"), pad BUTTON (a gamepad button
                       pressed: "A", "RT", "D-pad up"), type TEXT (typed, as
                       SDL's text input gives it), run COMMAND (a console command, the console
                       shut: "run win" ends the mission), quit
   --play-script file  headless: plays a script of steps through the game session (see
                       SkyNet.Game.Campaign.PlayScript) and exits 1 when a check fails; with
                       --screenshot it runs windowed and shows where the script ended
   --pos x,y,z         the eye (world units, Y up, -Z north: DOS (x, -y, -z)), in noclip;
                       default the player start, walking
   --yaw deg --pitch deg   the view (yaw about +Y, 0 looking -Z / north; pitch up positive)
   --difficulty low|med|high   DIFFICULTY: the robots' fire rate and the damage both ways (else the setting)
   --robot-ai classic|improved   ROBOT AI: DOS's robots or smarter movement and fire (else the setting)
   --detail low|med|high   RENDER DETAIL: far clip and depth-cue start (else the setting, DOS's high)
   --screenshot file.bmp   saves the last frame; --frames N quits after N frames
   --capture <dir>     a video's frames: every frame one fixed step of 1/fps s (not the wall
                       clock; one thread, no VSync) and the window, HUD included, saved as
                       <dir>\frame_000000.bmp, ... (--offscreen works); --capture-fps N (default 60),
                       --capture-frames N quits after N frames (as --frames)
   --camera-path file  the camera flies through the file's keys (lines "seconds x y z yaw pitch",
                       as --pos/--yaw/--pitch) by the capture's clock; no gun or panel drawn
   --no-hud            no gun, panel, hit flash or DM read-outs (videos; a demo's chase camera)
   --gpu vulkan|d3d12  the backend (Windows: Vulkan, else D3D12); --novsync draws unpaced (frame-time measurements)
   --gpu-debug         SDL_GPU's debug mode: the D3D12 debug layer (Windows' Graphics Tools) or the
                       Vulkan validation layers (the Vulkan SDK), their messages in the log
   --width N --height N    the window's size for this run (else the setting, 1280 x 720)
   --fullscreen        fullscreen in the desktop's resolution for this run (else the setting)
   --walk-test N       headless: walks forward from the start (or --pos) for N ticks at 60 Hz and
                       prints the feet every half second; --walk-to x,z steers towards a point,
                       --walk-run holds RUN, --walk-every N prints every N ticks (default 30)
   --fire-test         headless: from the start (or --pos/--yaw/--pitch) fires the UZI, swings the
                       pipe, throws a pipe bomb and fires a rocket, and prints every hit
   --fire-demo         windowed: fires the UZI for a second and throws a pipe bomb (screenshots)
   --threads single|split  single: all on main; split (default): main
                       presents, the simulation ticks and the frame build records on threads of their own
   --churn             stress: a worker thread makes, updates and destroys textures and meshes every frame
   --no-music          no score; --no-sound mutes everything
   --offscreen         a hidden window and no sound (checks and screenshots that must not take the
                       desktop's focus or make noise); the environment variable SKYNET_OFFSCREEN=1
                       does the same for every run
   --hires-hud         the 640 x 480 panel art (MDMDHRES.BSA), else the setting
   --hud classic|modern   DISPLAY's HUD STYLE for this run (else the setting)
   --music-wav out.wav [seconds]   renders the map's song (default 30 s) to a WAV file and quits
   --console "lines"   opens the developer console and runs the lines (';' between commands) once
                       the game has started (checks, screenshots); the history is not kept then
   --console-log       the log on stdout too, into the cmd window the game was started from (the
                       game has no console window of its own); the log file is always written
   --log-dir <dir>     the log files in dir (Android: the app's folder on the shared storage), else
                       logs beside the game or the app-data folder
   --debug-overlay     the debug overlay on for this run (F12 / `debug` keep it in the settings)
   --fps               the FPS readout on for this run (F11 / `fps` keep it in the settings)
   --touch             the on-screen touch controls always shown in play (Android shows them while
                       fingers play): their layout on the desktop
   --look original|enhanced   the DISPLAY screen's LOOK for this run (else the setting)
   --shadows off|low|high     ENHANCED OPTIONS' SHADOWS for this run (else the setting)
   --renderer default|ascii|engraving   DISPLAY's RENDERER for this run (else the setting)
   --stereo <layout>          stereo output for this run, not saved (off, sbs, sbsr, sbsfull, crossview,
                              tab, tabr, int, intr, viewer; else the setting; the console's stereo)
   --canvas-depth <units>     the HUD's and menus' depth in stereo for this run (0: zero parallax)
   --viewer <lens>            the phone viewer's lens for this run (generic, cardboard1, cardboard2, flat)
   --stereo-grid              the stereo output shows a test grid in place of the eyes (the lens alone)
   --screen-mm <mm>           the screen's width for the phone viewer's lenses (else the phone's; desktop tests)
   --head off|gyro|scripted   head tracking for this run (scripted: a slow sweep, for desktop tests)
   --aim coupled|decoupled    whether the head turns the aim (decoupled: the body follows slowly)
   --aa off|fxaa|msaa2|msaa4  ENHANCED OPTIONS' ANTI-ALIASING for this run (else the setting)
   --depth-sharing on|off     diagnostics: the ENHANCED scene pass reuses the depth pre-pass (default off)
   --bake              bakes the map blocks that are missing or stale (cache/skynet, and
                       cache/shock when Future Shock's data is beside) and exits; --rebake
                       bakes every map again. A normal start does the same for the game played
                       ("PREPARING GAME DATA" over the title) before the title comes up
   --bake-irradiance MAP|all   bakes the ENHANCED look's bounced light of a map (or every map)
                       into cache\lighting\<game>\<key>\MAP.NNN.reiv beside the game and exits
                       (an ENHANCED load bakes a missing one itself: "PREPARING LIGHTING")
   --record NAME       records a demo from the start of --mission / --map to demos\NAME.sndemo
                       beside the game (written when the run ends or on `stop`)
   --playdemo NAME     plays demos\NAME.sndemo (a path works too) and reports a desync;
                       --timedemo NAME plays it as fast as it renders, reports the frame rate and quits.
                       --benchmark with either skips the per-tick desync checks (frame rate only).
                       A network demo (recorded with --record NAME beside --host / --join, or the
                       console's record in a network game) plays its messages back: no desync check
   --rehash NAME|PATH  plays a campaign demo's inputs as --timedemo does and writes it again
                       with this build's per-tick checks (after an intended gameplay change);
                       the file it replaces is kept as NAME.sndemo.old (.old2... when taken)
   --freeze            no simulation ticks once the map is in and a fixed animation clock (the
                       level's records, the water's shimmer, the robots, the drops, the weapon):
                       two runs draw the same frame (tools/lookshots.ps1's regression shots)
   --workers N         the job pool's worker threads for this run (0: none; else the setting)
   --host=MAP.NNN | --join=HOST[:PORT] [...]   a network deathmatch in the window
                       (docs/command-line.md "Network deathmatch" lists its options)
   --help              this text (all options: docs/command-line.md; console
                       commands: docs/console.md)
)HELP";
}

std::optional<Options> Options::parse(const std::vector<std::string>& args,
                                      std::string& error) {
    error.clear();
    Options o;
    if (is_offscreen_environment()) {
        o.offscreen = true;
        o.no_sound = true;
        o.no_music = true;
    }

    try {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string& arg = args[i];
            const std::optional<std::string> value =
                i + 1 < args.size() ? std::optional<std::string>(args[i + 1])
                                    : std::nullopt;

            if (arg == "--data") {
                o.data = value;
                ++i;
            } else if (arg == "--pick-data") {
                o.pick_data = true;
            } else if (arg == "--mod") {
                o.mod = need(value, "--mod needs a name");
                ++i;
            } else if (arg == "--no-mods") {
                o.mod = std::string();
            } else if (arg == "--mods-dir") {
                const std::string& folder = need(value, "--mods-dir needs a folder");
                std::error_code code;
                const std::filesystem::path full =
                    std::filesystem::absolute(
                        std::filesystem::u8path(folder), code);
                if (code) {
                    bad(code.message());
                }
                o.mods_dir = full.u8string();
                ++i;
            } else if (arg == "--editor-link") {
                o.editor_link = parse_int(value, "--editor-link needs a port");
                ++i;
            } else if (arg == "--map") {
                o.map = parse_int(value, "--map needs a number");
                ++i;
            } else if (arg == "--mission") {
                o.mission = parse_int(value, "--mission needs a number");
                ++i;
            } else if (arg == "--play-script") {
                o.play_script = need(value, "--play-script needs a file");
                ++i;
            } else if (arg == "--no-briefing") {
                o.no_briefing = true;
            } else if (arg == "--menu-script") {
                o.menu_script = need(value, "--menu-script needs steps");
                ++i;
            } else if (arg == "--bind") {
                const std::string& address = need(value, "--bind needs an address");
                if (!is_address(address)) {
                    bad("--bind needs an address, not '" + address + "'");
                }
                o.net_bind = address;
                ++i;
            } else if (arg == "--master") {
                o.net_master = need(value, "--master needs HOST:PORT");
                ++i;
            } else if (arg == "--yaw") {
                o.yaw = parse_float(value, "--yaw needs degrees");
                ++i;
            } else if (arg == "--pitch") {
                o.pitch = parse_float(value, "--pitch needs degrees");
                ++i;
            } else if (arg == "--screenshot") {
                o.screenshot = value;
                ++i;
            } else if (arg == "--frames") {
                o.frames = parse_int(value, "--frames needs a number");
                ++i;
            } else if (arg == "--capture") {
                o.capture = need(value, "--capture needs a folder");
                ++i;
            } else if (arg == "--camera-path") {
                o.camera_path = need(value, "--camera-path needs a file");
                ++i;
            } else if (arg == "--no-hud") {
                o.no_hud = true;
            } else if (arg == "--capture-fps") {
                o.capture_fps = parse_capture_fps(value.value_or(""));
                ++i;
            } else if (arg == "--capture-frames") {
                o.frames = parse_capture_frames(value.value_or(""));
                ++i;
            } else if (arg == "--gpu") {
                const auto gpu =
                    retroeng::render::gpu_backends::parse(value.value_or(""));
                if (!gpu) {
                    bad("--gpu takes vulkan or d3d12");
                }
                o.gpu = *gpu;
                ++i;
            } else if (arg == "--novsync" || arg == "--no-vsync") {
                o.no_vsync = true;
            } else if (arg == "--gpu-debug") {
                o.gpu_debug = true;
            } else if (arg == "--width") {
                o.width = window_side(value);
                ++i;
            } else if (arg == "--height") {
                o.height = window_side(value);
                ++i;
            } else if (arg == "--fullscreen") {
                o.fullscreen = true;
            } else if (arg == "--console-log") {
                o.console_log = true;
            } else if (arg == "--log-dir") {
                o.log_dir = need(value, "--log-dir needs a folder");
                ++i;
            } else if (arg == "--debug-overlay") {
                o.debug_overlay = true;
            } else if (arg == "--threads") {
                const std::string& word = need(value, "--threads takes single or split");
                if (word == "single") {
                    o.threads = LoopThreads::Single;
                } else if (word == "split") {
                    o.threads = LoopThreads::Split;
                } else {
                    bad("--threads takes single or split");
                }
                ++i;
            } else if (arg == "--fps") {
                o.fps = true;
            } else if (arg == "--touch") {
                o.touch = true;
            } else if (arg == "--freeze") {
                o.freeze = true;
            } else if (arg == "--benchmark") {
                o.benchmark = true;
            } else if (arg == "--record") {
                o.record = need(value, "--record needs a name");
                ++i;
            } else if (arg == "--playdemo") {
                o.play_demo = need(value, "--playdemo needs a name");
                ++i;
            } else if (arg == "--timedemo") {
                o.play_demo = need(value, "--timedemo needs a name");
                o.time_demo = true;
                ++i;
            } else if (arg == "--rehash") {
                o.play_demo = need(value, "--rehash needs a name");
                o.time_demo = true;
                o.rehash = true;
                ++i;
            } else if (arg == "--bake") {
                o.bake = true;
            } else if (arg == "--bake-irradiance") {
                // G6: a map number or all.
                const std::string which =
                    need(value, "--bake-irradiance takes a map number or all");
                if (which != Options::all_maps) {
                    (void)parse_int(which, "--bake-irradiance takes a map number or all");
                }
                o.bake_irradiance = which;
                ++i;
            } else if (arg == "--workers") {
                o.workers = std::clamp(
                    parse_int(value, "--workers needs a number"), 0,
                    retroeng::JobSystem::max_workers);
                ++i;
            } else if (arg == "--gen-hires") {
                o.gen_hires = need(value, "--gen-hires needs a mods folder");
                ++i;
            } else if (arg == "--gen-relief") {
                o.gen_relief = need(value, "--gen-relief needs a mod folder");
                ++i;
            } else if (arg == "--gen-materials") {
                o.gen_materials = need(value, "--gen-materials needs a file");
                ++i;
            } else if (arg == "--banks") {
                o.banks = need(value, "--banks needs a list");
                ++i;
            } else if (arg == "--rebake") {
                o.bake = true;
                o.rebake = true;
            } else if (arg == "--stereo") {
                const std::optional<retroeng::render::StereoOutput> stereo =
                    retroeng::render::StereoOutput::parse(value.value_or(""));
                if (!stereo) {
                    bad("--stereo takes " + stereo_names());
                }
                o.stereo = *stereo;
                ++i;
            } else if (arg == "--head") {
                o.head = head_tracking(value);
                ++i;
            } else if (arg == "--aim") {
                o.aim = aim_coupling(value);
                ++i;
            } else if (arg == "--viewer") {
                const std::string& lens = need(
                    value, "--viewer takes generic, cardboard1, cardboard2, flat");
                if (!retroeng::render::LensProfile::preset(lens)) {
                    bad("--viewer takes generic, cardboard1, cardboard2, flat");
                }
                o.viewer = lowered(lens);
                ++i;
            } else if (arg == "--canvas-depth") {
                o.canvas_depth = parse_int(value, "--canvas-depth needs a depth");
                ++i;
            } else if (arg == "--stereo-grid") {
                o.stereo_grid = true;
            } else if (arg == "--screen-mm") {
                o.screen_mm = parse_float(value, "--screen-mm needs a width");
                ++i;
            } else if (arg == "--hud") {
                const std::string& style = need(value, "--hud takes classic or modern");
                if (style == "classic") {
                    o.hud_style = hud::HudStyle::Classic;
                } else if (style == "modern") {
                    o.hud_style = hud::HudStyle::Modern;
                } else {
                    bad("--hud takes classic or modern");
                }
                ++i;
            } else if (arg == "--look") {
                const std::string& look = need(value, "--look takes original or enhanced");
                if (look == "original") {
                    o.look = Look::Original;
                } else if (look == "enhanced") {
                    o.look = Look::Enhanced;
                } else {
                    bad("--look takes original or enhanced");
                }
                ++i;
            } else if (arg == "--renderer") {
                const std::optional<retroeng::render::RenderStyle> style =
                    menu::ViewStyles::style_from(value.value_or(""));
                if (!style) {
                    bad("--renderer takes default, ascii or engraving");
                }
                o.style = *style;
                ++i;
            } else if (arg == "--depth-sharing") {
                const std::string& sharing =
                    need(value, "--depth-sharing takes on or off");
                if (sharing == "on") {
                    o.depth_sharing = retroeng::render::DepthSharing::On;
                } else if (sharing == "off") {
                    o.depth_sharing = retroeng::render::DepthSharing::Off;
                } else {
                    bad("--depth-sharing takes on or off");
                }
                ++i;
            } else if (arg == "--shadows") {
                const std::string& shadows = need(value, "--shadows takes off, low or high");
                if (shadows == "off") {
                    o.shadows = retroeng::render::ShadowQuality::Off;
                } else if (shadows == "low") {
                    o.shadows = retroeng::render::ShadowQuality::Low;
                } else if (shadows == "high") {
                    o.shadows = retroeng::render::ShadowQuality::High;
                } else {
                    bad("--shadows takes off, low or high");
                }
                ++i;
            } else if (arg == "--aa") {
                const std::string& aa = need(value, "--aa takes off, fxaa, msaa2 or msaa4");
                if (aa == "off") {
                    o.anti_aliasing = retroeng::render::AntiAliasing::Off;
                } else if (aa == "fxaa") {
                    o.anti_aliasing = retroeng::render::AntiAliasing::Fxaa;
                } else if (aa == "msaa2") {
                    o.anti_aliasing = retroeng::render::AntiAliasing::Msaa2;
                } else if (aa == "msaa4") {
                    o.anti_aliasing = retroeng::render::AntiAliasing::Msaa4;
                } else {
                    bad("--aa takes off, fxaa, msaa2 or msaa4");
                }
                ++i;
            } else if (arg == "--console") {
                o.console = need(value, "--console needs commands");
                ++i;
            } else if (arg == "--walk-test") {
                o.walk_test = parse_int(value, "--walk-test needs a number of ticks");
                ++i;
            } else if (arg == "--walk-run") {
                o.walk_run = true;
            } else if (arg == "--no-music") {
                o.no_music = true;
            } else if (arg == "--no-sound") {
                o.no_sound = true;
            } else if (arg == "--offscreen") {
                o.offscreen = true;
                o.no_sound = true;
                o.no_music = true;
            } else if (arg == "--fire-test") {
                o.fire_test = true;
            } else if (arg == "--fire-demo") {
                o.fire_demo = true;
            } else if (arg == "--churn") {
                o.churn = true;
            } else if (arg == "--hires-hud") {
                o.hires_hud = true;
            } else if (arg == "--music-wav") {
                double seconds = 30.0;
                if (i + 2 < args.size()) {
                    try {
                        std::size_t used = 0;
                        const double parsed = std::stod(args[i + 2], &used);
                        if (used == args[i + 2].size()) {
                            seconds = parsed;
                            ++i;
                        }
                    } catch (const std::exception&) {
                        // Not a length: the map's song, at the default.
                    }
                }
                MusicWav wav;
                wav.path = need(value, "--music-wav needs a file");
                wav.seconds = seconds;
                o.music_wav = std::move(wav);
                ++i;
            } else if (arg == "--walk-every") {
                o.walk_every =
                    std::max(1, parse_int(value, "--walk-every needs a number"));
                ++i;
            } else if (arg == "--walk-to") {
                const std::string& text = need(value, "--walk-to needs x,z");
                const std::vector<float> point = parse_floats(text, 2, "--walk-to needs x,z");
                o.walk_to = retroeng::Vec2{point[0], point[1]};
                ++i;
            } else if (arg == "--detail") {
                if (value && *value == "low") {
                    o.detail = Detail::Low;
                } else if (value && (*value == "med" || *value == "medium")) {
                    o.detail = Detail::Medium;
                } else {
                    o.detail = Detail::High;
                }
                ++i;
            } else if (arg == "--difficulty") {
                const std::string& level =
                    need(value, "--difficulty takes low, med or high");
                if (level == "low") {
                    o.difficulty = enemies::DifficultyLevel::Low;
                } else if (level == "med" || level == "medium") {
                    o.difficulty = enemies::DifficultyLevel::Medium;
                } else if (level == "high") {
                    o.difficulty = enemies::DifficultyLevel::High;
                } else {
                    bad("--difficulty takes low, med or high");
                }
                ++i;
            } else if (arg == "--robot-ai") {
                const std::string& word =
                    need(value, "--robot-ai takes classic or improved");
                enemies::RobotAi ai = enemies::RobotAi::Improved;
                if (!enemies::parse_robot_ai(word, ai)) {
                    bad("--robot-ai takes classic or improved");
                }
                o.robot_ai = ai;
                ++i;
            } else if (arg == "--pos") {
                const std::string& text = need(value, "--pos needs x,y,z");
                const std::vector<float> point = parse_floats(text, 3, "--pos needs x,y,z");
                o.position = retroeng::Vec3{point[0], point[1], point[2]};
                ++i;
            } else {
                error = "Unknown option " + arg;
                return std::nullopt;
            }
        }
    } catch (const std::exception& problem) {
        error = std::string("Bad command line: ") + problem.what();
        return std::nullopt;
    }

    // One side given: the other from the 16:9 the default has.
    if (o.width && !o.height) {
        o.height = std::max(settings::MenuSettings::min_window_side,
                            *o.width * settings::MenuSettings::default_window_height /
                                settings::MenuSettings::default_window_width);
    } else if (o.height && !o.width) {
        o.width = std::max(settings::MenuSettings::min_window_side,
                           *o.height * settings::MenuSettings::default_window_width /
                               settings::MenuSettings::default_window_height);
    }

    // A capture's frames follow one another on one thread: each is drawn from
    // the clock it was made at.
    if (o.capture) {
        o.threads = LoopThreads::Single;
        o.no_vsync = true;
    }

    if (o.screenshot && o.frames == std::numeric_limits<int>::max()) {
        o.frames = 60;
    }

    return o;
}

}  // namespace skynet::app
