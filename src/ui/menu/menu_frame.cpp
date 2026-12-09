// Port of SkyNet.Game/Menu/MenuFrame.cs.

#include "ui/menu/menu_frame.h"

#include <algorithm>
#include <cmath>

#include "ui/menu/menu_layout.h"

namespace skynet::menu {

using retroeng::Vec2;
using retroeng::render::Rect;
using retroeng::render::RectF;

namespace {

/// MathF.Round's default: nearest, ties to even.
float round_even(float value) { return std::nearbyint(value); }

}  // namespace

MenuFrame MenuFrame::for_canvas(float canvas_width, int height) {
    return MenuFrame(
        static_cast<int>(round_even(canvas_width /
                                    retroeng::render::Renderer::canvas_height *
                                    static_cast<float>(height))),
        height);
}

MenuFrame::MenuFrame(int width_, int height_)
    : width(width_),
      height(height_),
      scale_x(static_cast<float>(width_) / static_cast<float>(screen_width)),
      scale_y(static_cast<float>(height_) / static_cast<float>(screen_height)) {}

float MenuFrame::unit() const {
    return retroeng::render::Renderer::canvas_height /
           static_cast<float>(std::max(height, 1));
}

int MenuFrame::text_scale() const {
    return std::max(1, static_cast<int>(std::round(
                           std::min(scale_x, scale_y))));
}

float MenuFrame::pixel() const {
    return static_cast<float>(text_scale()) * unit();
}

MenuFrame MenuFrame::panel(const Rect& dos, float factor) const {
    float k = factor * std::min(static_cast<float>(width) / godot_width,
                                static_cast<float>(height) / godot_height);
    // Never past the window.
    k = std::min(
        k, std::min(static_cast<float>(width) /
                        static_cast<float>(std::max(dos.width, 1)),
                    static_cast<float>(height) /
                        static_cast<float>(std::max(dos.height, 1))));
    MenuFrame out = *this;
    // Centred, its top stays under the title's menu bar (a tall dialog
    // shrinks).
    const float bar = screen_y(static_cast<float>(MenuLayout::bar_height));
    k = std::min(k, (static_cast<float>(height) - 2.0f * bar) /
                        static_cast<float>(std::max(dos.height, 1)));
    out.scale_x = k;
    out.scale_y = k;
    out.origin_x = round_even(
        (static_cast<float>(width) - static_cast<float>(dos.width) * k) * 0.5f -
        static_cast<float>(dos.x) * k);
    out.origin_y = round_even(
        (static_cast<float>(height) - static_cast<float>(dos.height) * k) * 0.5f -
        static_cast<float>(dos.y) * k);
    return out;
}

float MenuFrame::screen_x(float x) const {
    return round_even(origin_x + x * scale_x);
}

float MenuFrame::screen_y(float y) const {
    return round_even(origin_y + y * scale_y);
}

RectF MenuFrame::canvas(float x, float y, float w, float h) const {
    const float l = screen_x(x);
    const float t = screen_y(y);
    const float r = screen_x(x + w);
    const float b = screen_y(y + h);
    return RectF{l * unit(), t * unit(), (r - l) * unit(), (b - t) * unit()};
}

RectF MenuFrame::canvas(const Rect& r) const {
    return canvas(static_cast<float>(r.x), static_cast<float>(r.y),
                  static_cast<float>(r.width),
                  static_cast<float>(r.height));
}

Vec2 MenuFrame::canvas_point(float x, float y) const {
    return Vec2{screen_x(x) * unit(), screen_y(y) * unit()};
}

RectF MenuFrame::window() const {
    return RectF{0.0f, 0.0f, static_cast<float>(width) * unit(),
                 static_cast<float>(height) * unit()};
}

Vec2 MenuFrame::to_dos(Vec2 canvas_) const {
    return Vec2{(canvas_.x / unit() - origin_x) / scale_x,
                (canvas_.y / unit() - origin_y) / scale_y};
}

}  // namespace skynet::menu
