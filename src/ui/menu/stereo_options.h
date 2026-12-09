#pragma once

// Port of the option helpers in SkyNet.Game/Menu/StereoScreen.cs: the 3D
// VIEW screen's steps and names, without SDL or the GPU.

#include <array>
#include <string>
#include <string_view>

#include "retroeng/platform/head_look.h"
#include "retroeng/platform/head_pose.h"
#include "retroeng/render/stereo.h"

namespace skynet::menu {

class StereoOptions {
public:
    /// DEPTH's steps (world units; the soldier's eye is 75 high).
    static constexpr std::array<int, 9> depths{50, 100, 150, 200, 300,
                                               500, 800, 1200, 2000};
    /// CANVAS DEPTH's steps (0: at the screen, the convergence depth).
    static constexpr std::array<int, 7> canvas_depths{0, 50, 100, 150,
                                                      200, 300, 500};
    /// HUD SIZE's steps (percent of a viewer's eye).
    static constexpr std::array<int, 5> hud_sizes{40, 50, 60, 70, 80};
    /// HUD HEIGHT's steps (percent of a viewer's eye half-height above its
    /// centre).
    static constexpr std::array<int, 7> hud_lifts{0, 5, 10, 15, 20, 25, 30};

    /// The viewer presets the VIEWER row steps through.
    static const std::array<std::string_view, 5>& viewers();

    static std::string step_mode(std::string_view mode, int step);
    static int step_separation(int separation, int step);
    static int step_depth(int depth, int step);
    static int step_canvas_depth(int depth, int step);
    static std::string step_viewer(std::string_view viewer, int step);
    static int step_hud_size(int size, int step);
    static int step_hud_lift(int lift, int step);

    static retroeng::platform::HeadTracking step_head(
        retroeng::platform::HeadTracking head, int step);
    static retroeng::platform::AimCoupling step_aim(
        retroeng::platform::AimCoupling aim, int step);

    /// "SIDE BY SIDE", "OFF", ... for the DEPTH screen's MODE row.
    static std::string mode_name(std::string_view mode);
    /// "GENERIC", "CARDBOARD", "NO LENS", "CUSTOM 0.44 0.16".
    static std::string viewer_name(std::string_view viewer, int lens_k1,
                                   int lens_k2);
};

}  // namespace skynet::menu
