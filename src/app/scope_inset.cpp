#include "app/scope_inset.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/renderer.h"

#include "app/app_tools.h"
#include "app/frame_snapshot.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "ui/hud/dos_hud.h"
#include "render/weapons/view_model.h"

namespace skynet::app {

namespace {

using weapons::LaserScope;
using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec4;
using retroeng::render::InsetContent;
using retroeng::render::InsetLayer;
using retroeng::render::RectF;
using retroeng::render::Renderer;
using retroeng::render::TextureHandle;
using retroeng::render::View;
using retroeng::render::ViewRemap;

// A 320 x 200 pixel in 640 x 480 ones.
constexpr Vec2 hires_pixel{640.0f / 320.0f, 480.0f / 200.0f};
constexpr float byte_max = 255.0f;

}  // namespace

void ScopeInset::draw(Renderer& renderer, const formats::GameData& data,
                      weapons::ViewModel& gun_model, const FrameSnapshot& s,
                      weapons::ScopeCover cover) {
    const int width = s.width;
    const int height = s.height;
    // Over the DOS gun art only (not a mod's 3D gun, not in stereo).
    if (!LaserScope::shown(s.view_model) || s.views.count() != 1 ||
        height <= 0) {
        return;
    }

    const std::optional<RectF> gun = gun_model.placed(
        s.view_model, s.view_model_pose, width, height, s.hud_style);
    if (!gun || !make_remap(renderer, data)) {
        return;
    }

    const std::vector<HudImage>& frames =
        gun_model.frames(LaserScope::record);
    if (frames.empty() || frames[0].width <= 0 || frames[0].height <= 0) {
        return;
    }

    // The monitor on the gun: DOS pixels from the frame's corner, in the
    // 640 x 480 set its screen's (x 2, x 2.4), through the art's pixels into
    // the rectangle the gun is drawn in (the hi-res frame fills its low
    // twin's: 313 x 235 into 150 x 93).
    const int frame = s.view_model_pose.record == s.view_model.record
                          ? s.view_model_pose.frame
                          : 0;
    const retroeng::render::Rect area =
        LaserScope::area(frame, gun_model.art_set());
    const Vec2 art = frames[0].from_hires ? hires_pixel : Vec2{1.0f, 1.0f};
    const float sx =
        art.x * gun->width / static_cast<float>(frames[0].width);
    const float sy =
        art.y * gun->height / static_cast<float>(frames[0].height);
    const RectF screen{gun->x + static_cast<float>(area.x) * sx,
                       gun->y + static_cast<float>(area.y) * sy,
                       static_cast<float>(area.width) * sx,
                       static_cast<float>(area.height) * sy};

    // Each scope pixel shows half a frame pixel (LaserScope::zoom), about the
    // crosshair the projection centres.
    const View& main = s.views.centre;
    const Vec2 crosshair =
        hud::DosHud::view_centre(width, height, s.hud_style);
    const Mat4 zoom = LaserScope::magnify(crosshair, width, height,
                                          Vec2{screen.width, screen.height});
    Mat4 unzoom;
    zoom.try_invert(unzoom);
    View view(main.view_projection * zoom, unzoom * main.clip_to_direction,
              main.position);
    ViewRemap remap;
    remap.table = table_;
    remap.ramp = ramp_;
    view.remap = remap;

    const float unit = Renderer::canvas_height / static_cast<float>(height);
    const RectF canvas{screen.x * unit, screen.y * unit, screen.width * unit,
                       screen.height * unit};
    renderer.fill_rect(canvas, sky_);
    if (!LaserScope::live(s.view_model, cover)) {
        return;
    }

    renderer.begin_inset(view, canvas, InsetContent::Scene,
                         InsetLayer::OverCanvas);
    renderer.end_inset();
}

bool ScopeInset::make_remap(Renderer& renderer,
                            const formats::GameData& data) {
    if (remap_data_ == &data && renderer.exists(table_) &&
        renderer.exists(ramp_)) {
        return true;
    }

    const std::optional<formats::Palette> palette = data.load_palette();
    if (!palette) {
        return false;
    }

    for (const TextureHandle old : {table_, ramp_}) {
        if (renderer.exists(old)) {
            renderer.destroy(old);
        }
    }

    // Index -> green for the original look, brightness -> green colour for
    // the enhanced one.
    const std::array<std::uint8_t, 256> table = LaserScope::remap(*palette);
    table_ = renderer.create_shade_table(table.data(), table.size(), 0);
    const std::vector<std::uint8_t> ramp = AppTools::scope_ramp(*palette);
    ramp_ = renderer.create_palette(ramp.data(), ramp.size());

    const int sky = LaserScope::background(*palette);
    sky_ = Vec4{static_cast<float>(palette->r(sky)) / byte_max,
                      static_cast<float>(palette->g(sky)) / byte_max,
                      static_cast<float>(palette->b(sky)) / byte_max, 1.0f};
    remap_data_ = &data;
    return true;
}

}  // namespace skynet::app
