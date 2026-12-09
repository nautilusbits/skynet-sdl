// Port of SkyNet.Game/Net/ScannerView.cs.

#include "ui/hud/scanner_view.h"

#include <algorithm>
#include <cmath>

#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/renderer.h"
#include "ui/hud/dos_hud.h"
#include "ui/hud/dm_hud.h"
#include "render/weapons/view_model.h"

namespace skynet::hud {

using retroeng::Vec2;
using retroeng::Vec4;
using retroeng::render::RectF;

void ScannerView::draw(retroeng::render::Renderer& renderer,
                       const weapons::ScannerPlot& plot, const RectF& gun,
                       hud::DosHud& hud, int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }

    const float unit =
        retroeng::render::Renderer::canvas_height / static_cast<float>(height);
    const float s = weapons::ViewModelLayout::scale(width, height);
    const Vec4 blip_colour = hud.colour(weapons::Scanner::blip_index);
    const Vec4 target = hud.colour(weapons::Scanner::target_index);
    for (const weapons::ScannerBlip& b : plot.blips) {
        const RectF r = blip(b, gun, s);
        renderer.fill_rect(
            RectF{r.x * unit, r.y * unit, r.width * unit, r.height * unit},
            b.target ? target : blip_colour);
    }

    retroeng::render::BitmapFont* font = hud.text_font();
    if (!plot.target || font == nullptr) {
        return;
    }

    // The target's name, centred on the bar under the screen.
    const Vec2 at{
        gun.x + (static_cast<float>(weapons::Scanner::name_at.x) + 0.5f) * s,
        gun.y + static_cast<float>(weapons::Scanner::name_at.y) * s};
    const int pixel = std::max(
        1, static_cast<int>(std::nearbyint(
               s / static_cast<float>(hud.text_grid()))));
    const Vec2 rounded{std::nearbyint(at.x), std::nearbyint(at.y)};
    retroeng::render::text_batcher::draw_shadowed(
        renderer, *font, *plot.target, rounded * unit,
        static_cast<float>(pixel) * unit, target, DmHud::shadow, 1,
        retroeng::render::TextAlign::centre);
}

RectF ScannerView::blip(const weapons::ScannerBlip& blip, const RectF& gun,
                        float scale) {
    return RectF{gun.x + static_cast<float>(blip.at.x) * scale,
                 gun.y + static_cast<float>(blip.at.y) * scale, scale, scale};
}

}  // namespace skynet::hud
