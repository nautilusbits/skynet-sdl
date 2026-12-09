#pragma once

// Port of SkyNet.App/Options.cs: the command line (help() lists the options).
// The record's fields keep the C# names in snake_case; the optional ones stay
// empty when the option was not given, so a caller tells "not given" (the
// settings) from an explicit choice.

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/frame_build_thread.h"
#include "retroeng/core/frame_capture.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/math.h"
#include "retroeng/platform/head_look.h"
#include "retroeng/platform/head_pose.h"
#include "retroeng/render/gpu_backend.h"
#include "ui/menu/default_gpu.h"
#include "retroeng/render/depth_sharing.h"
#include "retroeng/render/render_style.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/shadow_cascades.h"
#include "retroeng/render/stereo.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/robot_ai.h"
#include "gameplay/hud/hud_layout.h"
#include "core/look.h"
#include "settings/menu_settings.h"

namespace skynet::app {

/// The loop's threading (the engine's retroeng::LoopThreads, as the C# app uses
/// RetroEng.Loop.LoopThreads).
using LoopThreads = retroeng::LoopThreads;

struct Options {
    /// --music-wav's file and length.
    struct MusicWav {
        std::string path;
        double seconds = 30.0;

        bool operator==(const MusicWav& other) const {
            return path == other.path && seconds == other.seconds;
        }
        bool operator!=(const MusicWav& other) const { return !(*this == other); }
    };

    /// The animation clock (ms) under --freeze.
    static constexpr long frozen_clock_ms = 1000;

    /// The map without --map (the tools: --walk-test, --fire-test,
    /// --music-wav).
    static constexpr int default_map = 210;

    /// G6: --bake-irradiance's word for every map.
    static constexpr const char* all_maps = "all";

    std::optional<std::string> data;
    /// --pick-data: ask for the SkyNET folder even when one is known.
    bool pick_data = false;
    std::optional<int> map;
    std::optional<retroeng::Vec3> position;
    std::optional<float> yaw;
    std::optional<float> pitch;
    std::optional<Detail> detail;
    std::optional<std::string> screenshot;
    int frames = std::numeric_limits<int>::max();
    retroeng::render::GpuBackend gpu =
        menu::default_gpu(retroeng::platform::os_info::current());

    bool no_vsync = false;
    std::optional<int> walk_test;
    std::optional<retroeng::Vec2> walk_to;
    bool walk_run = false;
    int walk_every = 30;
    bool no_music = false;
    bool no_sound = false;
    bool offscreen = false;
    std::optional<MusicWav> music_wav;
    bool fire_test = false;
    bool fire_demo = false;
    bool hires_hud = false;

    std::optional<int> mission;
    std::optional<std::string> play_script;
    bool no_briefing = false;
    std::optional<enemies::DifficultyLevel> difficulty;
    std::optional<enemies::RobotAi> robot_ai;
    std::optional<std::string> menu_script;

    std::optional<int> width;
    std::optional<int> height;
    bool fullscreen = false;
    bool console_log = false;
    std::optional<std::string> console;
    /// --log-dir: the log files' folder (else logs beside the game, else the
    /// app-data folder).
    std::optional<std::string> log_dir;

    bool debug_overlay = false;
    bool fps = false;
    std::optional<Look> look;
    std::optional<hud::HudStyle> hud_style;
    bool freeze = false;
    bool touch = false;

    std::optional<retroeng::render::ShadowQuality> shadows;
    std::optional<retroeng::render::AntiAliasing> anti_aliasing;
    /// A mod list; "" for --no-mods (nothing from the settings' list).
    std::optional<std::string> mod;
    bool bake = false;
    bool rebake = false;
    /// G6: --bake-irradiance's map number, or all_maps.
    std::optional<std::string> bake_irradiance;

    bool gpu_debug = false;
    /// --bind's address (validated; kept as its text).
    std::optional<std::string> net_bind;
    std::optional<std::string> net_master;
    std::optional<std::string> record;
    std::optional<std::string> play_demo;
    bool time_demo = false;
    /// --benchmark: a demo plays without its per-tick checks (no desync
    /// report; the timedemo times rendering, not SessionHash).
    bool benchmark = false;
    /// --rehash: the demo (play_demo, timed) is written again with the
    /// checks of this build; the file it was kept as .old.
    bool rehash = false;
    std::optional<std::string> gen_hires;
    std::optional<std::string> banks;
    std::optional<std::string> gen_relief;
    std::optional<std::string> gen_materials;

    std::optional<std::string> mods_dir;
    std::optional<int> editor_link;
    std::optional<retroeng::render::StereoOutput> stereo;
    std::optional<int> workers;

    std::optional<retroeng::platform::HeadTracking> head;
    std::optional<retroeng::platform::AimCoupling> aim;
    std::optional<std::string> viewer;
    std::optional<int> canvas_depth;
    bool stereo_grid = false;
    bool churn = false;
    LoopThreads threads = LoopThreads::Split;
    std::optional<float> screen_mm;
    std::optional<retroeng::render::RenderStyle> style;
    /// --depth-sharing: diagnostics, the ENHANCED scene pass reuses the depth
    /// pre-pass; none: AppHost's default (off).
    std::optional<retroeng::render::DepthSharing> depth_sharing;
    std::optional<std::string> capture;
    /// --camera-path: a fly-through file (CameraPath), no gun or panel.
    std::optional<std::string> camera_path;
    /// --no-hud: the world alone (videos), as under --camera-path.
    bool no_hud = false;
    int capture_fps = retroeng::FrameCapture::default_fps;

    /// --map, else default_map.
    int map_or_default() const { return map.value_or(default_map); }

    /// The command line, as --help prints it.
    static const char* help();

    /// The options, or nullopt with the reason in `error`.
    static std::optional<Options> parse(const std::vector<std::string>& args,
                                        std::string& error);
};

}  // namespace skynet::app
