#pragma once

// Port of SkyNet.Game/Net/ScannerView.cs: FUN_0011ff00's plot drawn over the
// scanner's art (WEAPON13.CFA), the same in a deathmatch (DmHud) and in the
// campaign, in both looks (the art has no 3D view-model):
//
//   gun (screen pixels) --> + art pixel x s
//   blip      a palette 0xb3 square, s on a side
//   target    the same in 0x0c, its name centred under the screen
//             (deathmatch only)
//
// s = ViewModelLayout::scale, one pixel of the art's low frame.

#include "retroeng/render/rectangle.h"
#include "net/motion_detector.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::hud {
class DosHud;
}

namespace skynet::hud {

class ScannerView {
public:
    /// Draws `plot` on the art at `gun` of a `width` x `height` screen, in
    /// `hud`'s palette and font.
    static void draw(retroeng::render::Renderer& renderer,
                     const weapons::ScannerPlot& plot,
                     const retroeng::render::RectF& gun, hud::DosHud& hud,
                     int width, int height);

    /// A blip's square in screen pixels: its art pixel on the gun drawn at
    /// `gun`, `scale` screen pixels an art pixel.
    static retroeng::render::RectF blip(const weapons::ScannerBlip& blip,
                                        const retroeng::render::RectF& gun,
                                        float scale);
};

}  // namespace skynet::hud
