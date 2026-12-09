#include "ui/hud/end_banner.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "retroeng/core/math.h"
#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "ui/hud/dos_hud.h"
#include "assets/hud_art.h"

namespace skynet::hud {

using retroeng::Vec4;
using retroeng::render::Rect;
using retroeng::render::RectF;

EndBanner::EndBanner(retroeng::render::Renderer& renderer)
    : renderer_(&renderer) {}

EndBanner::~EndBanner() = default;

bool EndBanner::draw(const formats::GameData& data, HudArtSet set,
                     std::string_view image, int width, int height,
                     HudStyle style) {
    if (width <= 0 || height <= 0) {
        return false;
    }

    // A level's renderer scope may have let the palette go: the art is made
    // again.
    if (!art_ || data_ != &data || art_->set() != set ||
        !renderer_->exists(art_->palette())) {
        art_ = std::make_unique<HudArt>(*renderer_, data, set);
        data_ = &data;
    }

    const HudImage* art = art_->image(image);
    if (art == nullptr) {
        return false;
    }

    const Rect at = place(art->width, art->height, art->from_hires, width,
                          height, style);
    const float unit = retroeng::render::Renderer::canvas_height /
                       static_cast<float>(height);
    const RectF target{static_cast<float>(at.x) * unit,
                       static_cast<float>(at.y) * unit,
                       static_cast<float>(at.width) * unit,
                       static_cast<float>(at.height) * unit};
    renderer_->draw_image(
        art->handle, art_->palette(), art->size(),
        RectF{0.0f, 0.0f, static_cast<float>(art->width),
              static_cast<float>(art->height)},
        target, Vec4::one());
    return true;
}

Rect EndBanner::place(int w, int h, bool hires, int width, int height,
                      HudStyle style) {
    const float lines = hires ? 480.0f : 200.0f;
    const int n = std::max(
        1, static_cast<int>(std::nearbyint(static_cast<float>(height) / lines)));
    const retroeng::Vec2 c = DosHud::view_centre(width, height, style);
    return Rect{static_cast<int>(c.x) - (w >> 1) * n,
                static_cast<int>(c.y) - (h >> 1) * n, w * n, h * n};
}

}  // namespace skynet::hud
