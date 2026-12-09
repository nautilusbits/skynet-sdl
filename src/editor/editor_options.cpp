#include "editor/editor_options.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

#include "editor/editor_keys.h"

namespace skynet::editor {
namespace {

/// C#'s EndsWith(".bmp", StringComparison.OrdinalIgnoreCase).
bool ends_with_bmp(const std::string& text) {
    constexpr std::string_view ending = ".bmp";
    if (text.size() < ending.size()) {
        return false;
    }
    const std::size_t at = text.size() - ending.size();
    for (std::size_t i = 0; i < ending.size(); ++i) {
        char c = text[at + i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != ending[i]) {
            return false;
        }
    }
    return true;
}

/// C#'s int.TryParse with NumberStyles.Integer: optional sign, digits only.
bool parse_int(const std::string& text, int& out) {
    if (text.empty()) {
        return false;
    }
    std::size_t at = 0;
    const bool negative = text[0] == '-';
    if (text[0] == '-' || text[0] == '+') {
        at = 1;
    }
    if (at == text.size()) {
        return false;
    }
    long long value = 0;
    for (; at < text.size(); ++at) {
        const char c = text[at];
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
        if (value > 2147483648LL) {
            return false;
        }
    }
    if (negative) {
        value = -value;
    }
    if (value < -2147483648LL || value > 2147483647LL) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

/// C#'s float.TryParse with NumberStyles.Float: a whole string consumed,
/// leading and trailing whitespace allowed, no thousands separators.
bool parse_float(const std::string& text, float& out) {
    if (text.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || errno == ERANGE ||
        !std::isfinite(value)) {
        return false;
    }
    out = static_cast<float>(value);
    return true;
}

bool environment_offscreen() {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, "SKYNET_OFFSCREEN") == 0 && value != nullptr) {
        const bool on = std::string_view(value) == "1";
        std::free(value);
        return on;
    }
    return false;
#else
    const char* value = std::getenv("SKYNET_OFFSCREEN");
    return value != nullptr && std::string_view(value) == "1";
#endif
}

}  // namespace

SplashRequest EditorOptions::splash_request() const {
    if (splash) {
        return SplashRequest::Forced;
    }
    if (offscreen || capture || script || check_missions || check_ids ||
        cycle_missions) {
        return SplashRequest::Automated;
    }
    return SplashRequest::Normal;
}

std::string EditorOptions::help() {
    return
        "SkyNetEdit - the SkyNET mission editor\n"
        "Usage: SkyNetEdit [arguments]\n"
        "\n"
        "  --mission N                 the mission to open (default where the "
        "editor was when it closed, else 1)\n"
        "  --game skynet|shock         the data set whose missions open "
        "(default the data folder's; Future Shock's\n"
        "                              data lives beside SkyNET's, as the "
        "installer puts it)\n"
        "  --arena N                   opens deathmatch arena MAP.N (a "
        "NETLEVEL.PRS level) instead of a mission\n"
        "  --instance ID               the instance shown first (default the "
        "mission's start)\n"
        "  --data <dir>                the game's data folder or the SkyNET "
        "folder holding gamedata (else the\n"
        "                              preferences' Data folder, SKYNET_DATA, "
        "gamedata beside the editor, the folder\n"
        "                              picked before, else the editor asks "
        "for it)\n"
        "  --pick-data                 asks for the SkyNET folder again and "
        "remembers the new one\n"
        "  --mod <name>[,name]         mods in load order (later wins), as the "
        "game's --mod\n"
        "  --mods-dir <dir>            the mods folder holding the baked map "
        "blocks (default mods\\ beside the editor)\n"
        "  --look original|enhanced|flat  the viewport's look (default the "
        "preferences' default look)\n"
        "  --pos x,y,z                 the camera position (world units; "
        "default above the player start)\n"
        "  --yaw deg  --pitch deg      the camera direction\n"
        "  --width N  --height N       the window's size (default 1600 x 900)\n"
        "  --gpu vulkan|d3d12          the graphics backend (Windows: Vulkan, "
        "else D3D12)\n"
        "  --offscreen                 a hidden window (checks, screenshots); "
        "SKYNET_OFFSCREEN=1 does the same\n"
        "  --screenshot file.bmp       saves the 3D view (the Viewport window's "
        "picture) of frame N (--frames,\n"
        "                              default 3) and quits\n"
        "  --window-screenshot file.bmp  the whole window (panels included) of "
        "that frame too\n"
        "  --frames N                  quits after N frames\n"
        "  --capture <dir>             a video's frames: every frame one fixed "
        "step of 1/fps s (not the wall clock)\n"
        "                              and the whole window saved as "
        "<dir>\\frame_000000.bmp, ...; --capture-fps N\n"
        "                              (default 60), --capture-frames N quits "
        "after N frames (as --frames)\n"
        "  --script <file|steps>       a scripted take: steps run a frame at a "
        "time, wait N between them (a file's lines,\n"
        "                              else ';' between steps): commands, cam, "
        "tool, mouse, key, preview...\n"
        "  --click x,y                 a left click at that pixel of the view "
        "(the Viewport window's picture,\n"
        "                              from its top-left) once the camera is "
        "set and the window has its size\n"
        "  --check-missions            opens every mission (of --game), each "
        "instance drawn once: exit 1 on an error\n"
        "  --check-ids                 draws every panel and window of the "
        "mission: exit 1 on an ImGui ID\n"
        "                              conflict (two widgets of one window "
        "with one ID)\n"
        "  --cycle-missions N,M,...    opens the missions in turn: exit 1 on an "
        "error or a leaked texture or mesh\n"
        "  --prefs <file>              the preferences file (default "
        "SkyNetEdit.json beside the editor; an\n"
        "                              --offscreen run without it neither takes "
        "the user's settings nor writes them)\n"
        "  --game-settings <file>      the game's settings a preview reads "
        "(keys, mouse; never written;\n"
        "                              default the game's own, none "
        "--offscreen)\n"
        "  --open-menu <name>          that main menu shown open (screenshots)\n"
        "  --move key,dx,dy,dz         moves entity key (its MAP offset) of the "
        "shown level by dx, dy, dz once open\n"
        "  --select key                selects entity key (its MAP offset) of "
        "the shown level and flies to it\n"
        "  --preview, --preview-camera plays the shown instance (from its start "
        "or the camera) once open; Esc returns\n"
        "  --place kind:text           arms the first item of that Place "
        "palette (prop, robot, pickup, marker, light, sprite)\n"
        "                              whose label holds the text; --click then "
        "places it at that pixel\n"
        "  --save-as <name>            when the frames run out, saves the layers "
        "to the folder mod <name> (exit 1 if not)\n"
        "  --dock <panel>[,panel...]   docks the panels (by title) together into "
        "the main window's dock space\n"
        "                              (a layout check: exit 1 when they are "
        "not docked by frame 6)\n"
        "  --float <panel>             moves that panel off the main window into "
        "a window of its own (exit 1 if not)\n"
        "  --reset-layout              View > Reset layout at frame 8\n"
        "  --command \"<line>\"          runs editor commands once open (';' "
        "between them), e.g.\n"
        "                              \"asset.open texture 210/002\" (the "
        "Assets panel; asset.list lists kinds:\n"
        "                              textures, sprites, models, sounds, "
        "music, tables; also asset.select, asset.close,\n"
        "                              asset.override, asset.path, asset.show; "
        "\"pref showRobots false\" sets a\n"
        "                              preference by its name in the file, "
        "\"pref\" lists them, pref.reset resets them;\n"
        "                              \"table.open weapons\", table.set, "
        "table.revert, table.add, table.save: the Tables window;\n"
        "                              sound.replace, sound.uses, sound.settings, "
        "music.play, music.stop;\n"
        "                              model.replace, robot.replace, "
        "model.remove, robot.remove, model.sidecar,\n"
        "                              model.original: a model's or robot's "
        "replacement in the save mod;\n"
        "                              edit.copy, edit.cut, edit.paste "
        "[same|x,y], edit.duplicate, edit.drop,\n"
        "                              edit.snap, edit.align x|y|z "
        "min|centre|max, edit.distribute x|y|z: the selection)\n"
        "  --export-gltf NAME|all      writes .3D model NAME (or every model) as "
        "NAME.glb (glTF 2.0: textures,\n"
        "                              frames as morph targets + an animation) "
        "and quits, no window; a robot\n"
        "                              with segments also as NAME.robot.glb (one "
        "skinned mesh, a joint per\n"
        "                              segment, a clip per AIS block; exit 1 "
        "when NAME does not load;\n"
        "                              all skips the few models the game cannot "
        "load either)\n"
        "  --export-dir <dir>          where --export-gltf writes (default gltf\\ "
        "in the current folder)\n"
        "  --mcp [port]                serves the editor to AI agents over MCP "
        "on http://127.0.0.1:port/mcp (default\n"
        "                              the preferences' port; 0: any free one); "
        "off unless this or Preferences turn it on\n"
        "  --splash [file.bmp]         shows the start-up splash in an automated "
        "run too (--offscreen, --capture,\n"
        "                              --script skip it); with a file, the "
        "splash's last frame saved there\n"
        "  --imgui-demo                ImGui's demo window too\n"
        "  --console-log               the log on stdout too\n"
        "  --help                      this text (docs/command-line.md "
        "\"SkyNetEdit\")\n"
        "\n"
        "Keys (Help > Keys, F1):\n" +
        editor_keys::text() + "\n";
}

std::optional<EditorOptions> EditorOptions::parse(
    const std::vector<std::string>& args, std::string& error) {
    error.clear();
    EditorOptions o;
    o.offscreen = environment_offscreen();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        const bool has_value = i + 1 < args.size();
        const std::optional<std::string> next =
            has_value ? std::optional<std::string>(args[i + 1]) : std::nullopt;
        int number = 0;
        float real = 0.0f;
        const auto int_value = [&]() {
            return next && parse_int(*next, number);
        };
        const auto float_value = [&]() {
            return next && parse_float(*next, real);
        };

        if (arg == "--mission" && int_value()) {
            o.mission = number;
            ++i;
        } else if (arg == "--arena" && int_value()) {
            o.arena = number;
            ++i;
        } else if (arg == "--game" && next &&
                   (*next == "skynet" || *next == "shock")) {
            o.game = *next == "shock" ? formats::GameKind::FutureShock
                                      : formats::GameKind::SkyNet;
            ++i;
        } else if (arg == "--instance" && next) {
            o.instance = *next;
            ++i;
        } else if (arg == "--data" && next) {
            o.data = *next;
            ++i;
        } else if (arg == "--pick-data") {
            o.pick_data = true;
        } else if (arg == "--mod" && next) {
            o.mod = *next;
            ++i;
        } else if (arg == "--mods-dir" && next) {
            o.mods_dir = *next;
            ++i;
        } else if (arg == "--look" && next &&
                   (*next == "original" || *next == "enhanced" ||
                    *next == "flat")) {
            o.look = *next == "enhanced" ? Look::Enhanced
                                         : Look::Original;
            o.surfaces =
                *next == "flat" ? Surfaces::Flat : Surfaces::Textured;
            ++i;
        } else if (arg == "--yaw" && float_value()) {
            o.yaw = real;
            ++i;
        } else if (arg == "--pitch" && float_value()) {
            o.pitch = real;
            ++i;
        } else if (arg == "--width" && int_value()) {
            o.width = number;
            ++i;
        } else if (arg == "--height" && int_value()) {
            o.height = number;
            ++i;
        } else if (arg == "--frames" && int_value()) {
            o.frames = number;
            ++i;
        } else if (arg == "--screenshot" && next) {
            o.screenshot = *next;
            ++i;
        } else if (arg == "--window-screenshot" && next) {
            o.window_screenshot = *next;
            ++i;
        } else if (arg == "--capture" && next) {
            o.capture = *next;
            ++i;
        } else if (arg == "--capture-fps" && int_value() &&
                   number >= retroeng::FrameCapture::min_fps &&
                   number <= retroeng::FrameCapture::max_fps) {
            o.capture_fps = number;
            ++i;
        } else if (arg == "--script" && next) {
            o.script = *next;
            ++i;
        } else if (arg == "--splash" && next && ends_with_bmp(*next)) {
            o.splash = true;
            o.splash_shot = *next;
            ++i;
        } else if (arg == "--splash") {
            o.splash = true;
        } else if (arg == "--capture-frames" && int_value() && number > 0) {
            o.frames = number;
            ++i;
        } else if (arg == "--pos" && next) {
            std::vector<std::string> parts;
            std::string part;
            for (const char c : *next) {
                if (c == ',') {
                    parts.push_back(part);
                    part.clear();
                } else {
                    part.push_back(c);
                }
            }
            parts.push_back(part);
            if (parts.size() == 3 && parse_float(parts[0], real)) {
                const float x = real;
                if (parse_float(parts[1], real)) {
                    const float y = real;
                    if (parse_float(parts[2], real)) {
                        o.pos = retroeng::Vec3(x, y, real);
                        ++i;
                        continue;
                    }
                }
            }
            error = "Unknown or incomplete argument: " + arg;
            return std::nullopt;
        } else if (arg == "--click" && next) {
            std::vector<std::string> parts;
            std::string part;
            for (const char c : *next) {
                if (c == ',') {
                    parts.push_back(part);
                    part.clear();
                } else {
                    part.push_back(c);
                }
            }
            parts.push_back(part);
            if (parts.size() == 2 && parse_float(parts[0], real)) {
                const float x = real;
                if (parse_float(parts[1], real)) {
                    o.click = retroeng::Vec2(x, real);
                    ++i;
                    continue;
                }
            }
            error = "Unknown or incomplete argument: " + arg;
            return std::nullopt;
        } else if (arg == "--prefs" && next) {
            o.prefs = *next;
            ++i;
        } else if (arg == "--game-settings" && next) {
            o.game_settings = *next;
            ++i;
        } else if (arg == "--open-menu" && next) {
            o.open_menu = *next;
            ++i;
        } else if (arg == "--save-as" && next) {
            o.save_as = *next;
            ++i;
        } else if (arg == "--select" && int_value()) {
            o.select = number;
            ++i;
        } else if (arg == "--place" && next) {
            o.place = *next;
            ++i;
        } else if (arg == "--move" && next) {
            std::vector<std::string> parts;
            std::string part;
            for (const char c : *next) {
                if (c == ',') {
                    parts.push_back(part);
                    part.clear();
                } else {
                    part.push_back(c);
                }
            }
            parts.push_back(part);
            int key = 0;
            int dx = 0;
            int dy = 0;
            int dz = 0;
            if (parts.size() == 4 && parse_int(parts[0], key) &&
                parse_int(parts[1], dx) && parse_int(parts[2], dy) &&
                parse_int(parts[3], dz)) {
                o.move = MoveEntity{key, dx, dy, dz};
                ++i;
                continue;
            }
            error = "Unknown or incomplete argument: " + arg;
            return std::nullopt;
        } else if (arg == "--cycle-missions" && next) {
            std::vector<int> missions;
            bool good = true;
            std::string part;
            for (std::size_t at = 0; at <= next->size() && good; ++at) {
                if (at == next->size() || (*next)[at] == ',') {
                    int value = 0;
                    if (part.empty() || !parse_int(part, value)) {
                        good = false;
                        break;
                    }
                    missions.push_back(value);
                    part.clear();
                } else {
                    part.push_back((*next)[at]);
                }
            }
            if (good && !missions.empty()) {
                o.cycle_missions = std::move(missions);
                o.offscreen = true;
                ++i;
            } else {
                error = "Unknown or incomplete argument: " + arg;
                return std::nullopt;
            }
        } else if (arg == "--preview") {
            o.preview = false;
        } else if (arg == "--preview-camera") {
            o.preview = true;
        } else if (arg == "--gpu" && next &&
                   retroeng::render::gpu_backends::parse(*next)) {
            o.gpu = *retroeng::render::gpu_backends::parse(*next);
            ++i;
        } else if (arg == "--offscreen") {
            o.offscreen = true;
        } else if (arg == "--check-ids") {
            o.check_ids = true;
            o.offscreen = true;
        } else if (arg == "--check-missions") {
            o.check_missions = true;
            o.offscreen = true;
        } else if (arg == "--dock" && next) {
            std::vector<std::string> panels;
            std::string part;
            const auto flush = [&]() {
                const auto first = part.find_first_not_of(" \t");
                const auto last = part.find_last_not_of(" \t");
                if (first != std::string::npos) {
                    panels.push_back(part.substr(first, last - first + 1));
                }
                part.clear();
            };
            for (std::size_t at = 0; at <= next->size(); ++at) {
                if (at == next->size() || (*next)[at] == ',') {
                    flush();
                } else {
                    part.push_back((*next)[at]);
                }
            }
            if (!panels.empty()) {
                o.dock = std::move(panels);
                ++i;
            } else {
                error = "Unknown or incomplete argument: " + arg;
                return std::nullopt;
            }
        } else if (arg == "--float" && next) {
            o.float_panel = *next;
            ++i;
        } else if (arg == "--reset-layout") {
            o.reset_layout = true;
        } else if (arg == "--command" && next) {
            o.command = *next;
            ++i;
        } else if (arg == "--export-gltf" && next) {
            o.export_gltf = *next;
            ++i;
        } else if (arg == "--export-dir" && next) {
            o.export_dir = *next;
            ++i;
        } else if (arg == "--mcp" && int_value() && number >= 0 &&
                   number <= 65535) {
            o.mcp = true;
            o.mcp_port = number;
            ++i;
        } else if (arg == "--mcp") {
            o.mcp = true;
        } else if (arg == "--imgui-demo") {
            o.imgui_demo = true;
        } else if (arg == "--console-log") {
            o.console_log = true;
        } else {
            error = "Unknown or incomplete argument: " + arg;
            return std::nullopt;
        }
    }

    if ((o.screenshot || o.window_screenshot) && o.frames == INT_MAX) {
        o.frames = 3;
    }

    return o;
}

}  // namespace skynet::editor
