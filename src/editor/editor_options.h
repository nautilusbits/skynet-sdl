#pragma once

// Port of the EditorOptions record and its parser from SkyNet.Edit/Program.cs:
// the editor's command line (--mission, --data, --preview, --export-gltf, ...).
// main() parses it once; every field is optional and has the C# default.

#include <climits>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/frame_capture.h"
#include "retroeng/core/math.h"
#include "retroeng/render/gpu_backend.h"
#include "editor/splash_screen.h"
#include "editor/surfaces.h"
#include "formats/game_data.h"
#include "core/look.h"
#include "ui/menu/default_gpu.h"

namespace skynet::editor {

/// --move key,dx,dy,dz: entity `key` moved by a step once the mission is open.
struct MoveEntity {
    int key = 0;
    int x = 0;
    int y = 0;
    int z = 0;
};

struct EditorOptions {
    std::optional<int> mission;
    std::optional<std::string> instance;
    std::optional<std::string> data;
    /// --pick-data: ask for the SkyNET folder even when one is known.
    bool pick_data = false;
    std::optional<std::string> mod;
    std::optional<std::string> mods_dir;
    std::optional<Look> look;
    /// --look flat: the ORIGINAL look's solids untextured.
    std::optional<Surfaces> surfaces;
    std::optional<retroeng::Vec3> pos;
    std::optional<float> yaw;
    std::optional<float> pitch;
    int width = 1600;
    int height = 900;
    bool offscreen = false;
    retroeng::render::GpuBackend gpu =
        menu::default_gpu(retroeng::platform::os_info::current());
    std::optional<std::string> screenshot;
    int frames = INT_MAX;
    bool check_missions = false;
    /// --check-ids: every panel and window drawn, ImGui ID conflicts failing.
    bool check_ids = false;
    bool imgui_demo = false;
    bool console_log = false;
    std::optional<retroeng::Vec2> click;
    std::optional<std::string> prefs;
    /// The game's settings file a preview reads (--game-settings).
    std::optional<std::string> game_settings;
    std::optional<std::vector<int>> cycle_missions;
    std::optional<std::string> open_menu;
    std::optional<MoveEntity> move;
    std::optional<std::string> save_as;
    std::optional<std::string> place;
    std::optional<int> arena;
    std::optional<formats::GameKind> game;
    std::optional<int> select;
    std::optional<bool> preview;
    std::optional<std::vector<std::string>> dock;
    std::optional<std::string> float_panel;
    bool reset_layout = false;
    std::optional<std::string> command;
    std::optional<std::string> export_gltf;
    std::optional<std::string> export_dir;
    bool mcp = false;
    std::optional<int> mcp_port;
    std::optional<std::string> window_screenshot;
    std::optional<std::string> capture;
    int capture_fps = retroeng::FrameCapture::default_fps;
    std::optional<std::string> script;
    /// --splash: the start-up splash in an automated run too, its last frame
    /// saved to splash_shot when that is a file.
    bool splash = false;
    std::optional<std::string> splash_shot;

    /// How this run asks for the splash: --splash forces it; checks, hidden,
    /// captured and scripted runs skip it.
    SplashRequest splash_request() const;

    /// The --help text (the C# EditorOptions.Help, keys included).
    static std::string help();

    /// Parses `args` (the program's arguments without the program's name);
    /// empty and `error` set when an argument is unknown or incomplete.
    static std::optional<EditorOptions> parse(const std::vector<std::string>& args,
                                              std::string& error);
};

}  // namespace skynet::editor
