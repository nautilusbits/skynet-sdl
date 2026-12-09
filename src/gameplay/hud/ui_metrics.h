#pragma once

// Port of SkyNet.Game/Hud/UiMetrics.cs: DISPLAY's UI SCALE. AUTO keeps text
// readable on small, dense screens (phones), 1X draws it as the resolution
// gives, 1.5X and 2X raise AUTO's minimum (on a desktop too).
//
// Sizes that follow the screen's physical size, not only its pixels: text
// keeps at least MinTextMm a line where the screen's size is known (a phone),
// and the view's field of view below 4:3. Plain maths: tests run it for any
// screen.

namespace skynet::hud {

enum class UiScale { Auto, X1, X1_5, X2 };

class UiMetrics {
public:
    /// The shortest text line AUTO allows, in millimetres.
    static constexpr float min_text_mm = 2.5f;

    /// Screen pixels per millimetre the UI is sized for: the screen's own
    /// (`width_mm`, 0 when unknown) times the mode's factor; 0 for no minimum
    /// (1X, or AUTO on an unknown screen).
    static float px_per_mm(int width_px, float width_mm, UiScale mode);

    /// Screen pixels per font pixel: `base_scale`, or more so a `line_px` font
    /// line is at least min_text_mm tall.
    static int text_pixel(int base_scale, int line_px, float px_per_mm);

    /// The console's (and FPS readout's) font pixel in canvas units: whole
    /// screen pixels, one up to 1080 lines, two to 1800..., raised by
    /// text_pixel().
    static float console_pixel(int height, int line_px, float px_per_mm);

    /// The vertical field of view for a frame of `aspect`: `fov_y` at 4:3 and
    /// wider (they see more across); narrower frames keep 4:3's width and see
    /// more down.
    static float fov_y(float fov_y, float aspect);

private:
    /// Densities believed (60-800 dpi): an OEM's wrong one stays sane.
    static constexpr float min_px_per_mm = 60.0f / 25.4f;
    static constexpr float max_px_per_mm = 800.0f / 25.4f;
    /// A 96 dpi desktop: what 1.5X and 2X assume where the size is unknown.
    static constexpr float desktop_px_per_mm = 96.0f / 25.4f;
    /// The 4:3 frame the field of view is set for; narrower frames widen it
    /// down.
    static constexpr float base_aspect = 4.0f / 3.0f;
};

/// DISPLAY's UI SCALE's value names, in UiScale's order (AUTO, 1X, 1.5X, 2X).
const char* ui_scale_name(UiScale scale);

}  // namespace skynet::hud
