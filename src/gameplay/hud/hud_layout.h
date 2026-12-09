#pragma once

// Port of the HUD geometry in SkyNet.Game/Hud/DosHud.cs (and
// Hud/ModernLayout.cs's style): the DOS 320 x 200 screen with its 40-line
// panel, its panel scale (the window's width, capped at 2/9 of its height),
// and the view centre above the panel that the projection and the gun aim at.
// The panel's drawing needs the renderer and comes later; the geometry is
// shared with the view-model layout now.

#include <cmath>

#include "retroeng/core/math.h"

namespace skynet::hud {

/// Which HUD the game draws: DOS's PANEL0 across the bottom (the view centred
/// above it) or the compact corner widgets over a full-frame view
/// (ModernLayout).
enum class HudStyle { Classic, Modern };

/// DOS's screen, as the panel's art is laid out on it.
inline constexpr int screen_width = 320;
inline constexpr int screen_height = 200;
inline constexpr int panel_height = 40;

/// Screen pixels per DOS pixel across the panel: it spans the window.
inline float panel_scale_x(int width) {
    return static_cast<float>(width) / static_cast<float>(screen_width);
}

/// Screen pixels per DOS pixel down the panel: as across, but the panel stays
/// within 2/9 of the height (the Godot port's 160 of 720 lines).
inline float panel_scale_y(int width, int height) {
    return std::fmin(panel_scale_x(width),
                     static_cast<float>(height) * (2.0f / 9.0f) /
                         static_cast<float>(panel_height));
}

/// Screen pixels the panel covers at the bottom (0 in the MODERN HUD): the
/// view's projection centre belongs in the middle of what is left.
inline int panel_pixels(int width, int height,
                        HudStyle style = HudStyle::Classic) {
    return style == HudStyle::Modern
               ? 0
               : static_cast<int>(std::rint(
                     static_cast<float>(panel_height) *
                     panel_scale_y(width, height)));
}

/// The aim point DOS uses, (160, 80) of its screen: the middle of the view
/// above the panel (the frame's middle in the MODERN HUD).
inline retroeng::Vec2 view_centre(int width, int height,
                                  HudStyle style = HudStyle::Classic) {
    return retroeng::Vec2{
        std::floor(static_cast<float>(width) * 0.5f),
        std::floor(static_cast<float>(height - panel_pixels(width, height, style)) *
                   0.5f)};
}

}  // namespace skynet::hud
