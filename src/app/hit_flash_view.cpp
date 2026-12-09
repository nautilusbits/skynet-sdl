#include "app/hit_flash_view.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"

#include "app/frame_snapshot.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "gameplay/campaign/hit_flash.h"
#include "render/level.h"

namespace skynet::app {

namespace {

using retroeng::Vec4;
using retroeng::render::Renderer;

/// The hit flash's red (DmHud's); the strength is its alpha.
constexpr Vec4 flash_red{0.8f, 0.1f, 0.05f, 1.0f};

}  // namespace

void HitFlashView::draw(Renderer& renderer, const formats::GameData& data,
                        const FrameSnapshot& s) {
    if (!s.hit_flash_row) {
        return;
    }

    // Enhanced: a red fill at the row's strength (DmHud's flash).
    const retroeng::render::RectF canvas{0.0f, 0.0f, renderer.canvas_width(),
                                         Renderer::canvas_height};
    if (s.level != nullptr && s.level->enhanced()) {
        Vec4 red = flash_red;
        red.w = s.hit_flash_strength;
        renderer.fill_rect(canvas, red);
        return;
    }

    // Original: DOS remaps the view's pixels through the SHADE.003 row, after
    // the gun and before the panel: the scene again as an inset under the
    // canvas. Not in stereo, as the scope.
    const int row = *s.hit_flash_row;
    if (s.views.count() != 1 || !make_tables(renderer, data) || row < 0 ||
        row >= static_cast<int>(tables_.size())) {
        return;
    }

    const retroeng::render::View& main = s.views.centre;
    retroeng::render::View view(main.view_projection, main.clip_to_direction,
                                main.position);
    view.lens = main.lens;
    view.style = main.style;
    retroeng::render::ViewRemap remap;
    remap.table = tables_[static_cast<std::size_t>(row)];
    view.remap = remap;
    renderer.begin_inset(view, canvas, retroeng::render::InsetContent::Scene,
                         retroeng::render::InsetLayer::UnderCanvas);
    renderer.end_inset();
}

bool HitFlashView::make_tables(Renderer& renderer,
                               const formats::GameData& data) {
    const auto exists = [&renderer](retroeng::render::TextureHandle table) {
        return renderer.exists(table);
    };
    if (tables_data_ == &data &&
        tables_.size() ==
            static_cast<std::size_t>(campaign::HitFlash::rows) &&
        std::all_of(tables_.begin(), tables_.end(), exists)) {
        return true;
    }

    const std::optional<std::vector<std::uint8_t>> table =
        campaign::HitFlash::load_table(data);
    if (!table) {
        return false;
    }

    // One single-level shade table per row.
    for (const retroeng::render::TextureHandle old : tables_) {
        if (renderer.exists(old)) {
            renderer.destroy(old);
        }
    }
    tables_.clear();
    for (int i = 0; i < campaign::HitFlash::rows; ++i) {
        const std::size_t at =
            static_cast<std::size_t>(i) * formats::Palette::colors;
        tables_.push_back(renderer.create_shade_table(
            table->data() + at, formats::Palette::colors, 0));
    }

    tables_data_ = &data;
    return true;
}

}  // namespace skynet::app
