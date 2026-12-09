#pragma once

// Port of SkyNet.Game/Weapons/LaserScope.cs: the laser rifle's scope screen
// (issue #12, SKYNET.EXE v1.01). Every frame, after the 3D view:
//
//  3D frame --> FUN_001371b4: (w/2 x h/2) around the crosshair [0x6e230],
//               each pixel through the green table, doubled with neighbours
//               averaged --> buffer 0x54f08 (w x h)
//  gun drawn -> FUN_00125d1a: record 7 held -> FUN_00137178 copies the buffer
//               onto the gun at its corner + table 0x444a6[frame]
//
// So the screen is the main view's centre at `zoom` x, live, firing or not;
// hidden with the gun (death, vehicles).

#include <array>
#include <cstdint>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "gameplay/hud/hud_state.h"
#include "render/weapons/view_model.h"
#include "core/hud_art_set.h"

namespace skynet::formats {
class Palette;
}

namespace skynet::weapons {

/// What lies over the gun: nothing, or a menu or the console.
enum class ScopeCover { None, Screen };

class LaserScope {
public:
    static constexpr int record = 7;
    static constexpr int zoom = 2;
    /// The screen's size in 320 x 200 pixels (0x137100: 0x2c x 0x1e).
    static constexpr int pixels_width = 44;
    static constexpr int pixels_height = 30;

    /// Whether the screen is drawn: the laser rifle's view-model is.
    static bool shown(const ViewModelState& state);
    /// Whether the screen shows its live picture: the engine draws an inset
    /// over all of the canvas, so a covered one stays blank (#86).
    static bool live(const ViewModelState& state, ScopeCover cover);

    /// The screen in 320 x 200 pixels from the gun frame's top-left at
    /// animation `frame`; past the table, its last.
    static retroeng::render::Rect area(int frame, HudArtSet set);

    /// The green table (0x137100): each index by its 6-bit brightness
    /// avg(r, g, b) to dark - brightness * 2/5, at most bright.
    static std::array<std::uint8_t, 256> remap(const formats::Palette& palette);

    /// The scope's clip space from the main view's: zoom x about the
    /// `crosshair` (frame pixels), so each scope pixel shows half a frame
    /// pixel. The crosshair sits above the panel, off the frame's middle
    /// (issue #18).
    ///
    ///  ndc' = k * (ndc - crosshair's ndc),  k = zoom * frame / scope
    ///  (in clip: - k * c * w)
    static retroeng::Mat4 magnify(const retroeng::Vec2& crosshair,
                                  int frame_width, int frame_height,
                                  const retroeng::Vec2& scope);

    /// The scope's ground where nothing is drawn: the cleared frame's index
    /// (Level::night_sky_index) through the green table, as DOS's buffer
    /// holds it (issue #23).
    static std::uint8_t background(const formats::Palette& palette);

private:
    // The green ramp: brightest to darkest palette index.
    static constexpr int bright = 0xb2;
    static constexpr int dark = 0xbe;
};

}  // namespace skynet::weapons
