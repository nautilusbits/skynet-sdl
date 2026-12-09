// Port of SkyNet.Game/Hud/TouchView.cs.

#include "ui/hud/touch_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

#include "retroeng/platform/touch_controls.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/renderer.h"
#include "ui/hud/touch_layout.h"

namespace skynet::hud {

namespace {

using retroeng::Vec2;
using retroeng::Vec4;
using retroeng::render::BitmapFont;
using retroeng::render::RectF;
using retroeng::render::Renderer;

constexpr Vec4 fill{0.02f, 0.06f, 0.03f, 0.35f};
constexpr Vec4 held_fill{0.30f, 0.85f, 0.40f, 0.55f};
constexpr Vec4 selected_fill{0.85f, 0.75f, 0.20f, 0.45f};
constexpr Vec4 edge{0.40f, 0.95f, 0.45f, 0.35f};
constexpr Vec4 bracket{0.55f, 1.0f, 0.65f, 0.9f};
constexpr Vec4 ink{0.55f, 1.0f, 0.65f, 0.95f};
constexpr Vec4 held_ink{0.9f, 1.0f, 0.9f, 1.0f};

/// A bracket's arm and the icon's size, parts of the side.
constexpr float arm_part = 0.22f;
constexpr float icon_part = 0.42f;

/// The stick at rest, its alpha against a pushed one.
constexpr float rest_alpha = 0.45f;
constexpr int ring_dots = 28;
constexpr float knob_part = 0.45f;
constexpr int disc_strips = 12;
constexpr float tau = 6.28318530717958647692f;

/// The canvas units of a window pixel.
float unit_of(const Vec2& screen) {
    return Renderer::canvas_height / std::max(screen.y, 1.0f);
}

/// The outline's width: 2 density pixels, at least one window pixel.
float line_of(const retroeng::platform::TouchControls& touch, float unit) {
    return std::max(1.0f, std::round(2.0f * touch.scale())) * unit;
}

Vec4 faded(Vec4 colour, float alpha) {
    colour.w *= alpha;
    return colour;
}

/// Words drawn for an engine label (the rest as is).
std::string_view word_of(std::string_view label) {
    return label == "ALT" ? std::string_view("THROW") : label;
}

/// A rectangle from a corner by a signed size.
RectF span(float x, float y, float w, float h) {
    return RectF{std::min(x, x + w), std::min(y, y + h), std::fabs(w),
                 std::fabs(h)};
}

/// A square dot of side `size` about a point.
void dot(Renderer& r, const Vec2& p, float size, const Vec4& colour) {
    r.fill_rect(RectF{p.x - size / 2.0f, p.y - size / 2.0f, size, size},
                colour);
}

/// A line of square dots (the HUD's pixel look).
void line(Renderer& r, const Vec2& a, const Vec2& b, float stroke,
          const Vec4& colour) {
    const int steps = std::max(
        1, static_cast<int>(std::ceil(distance(a, b) / (stroke * 0.5f))));
    for (int i = 0; i <= steps; ++i) {
        dot(r, lerp(a, b, static_cast<float>(i) / static_cast<float>(steps)),
            stroke, colour);
    }
}

/// A chevron pointing along `dir` (a unit axis).
void chevron(Renderer& r, const Vec2& c, float h, const Vec2& dir,
             float stroke, const Vec4& colour) {
    const Vec2 side{dir.y, dir.x};
    const Vec2 tip = c + dir * h * 0.5f;
    line(r, tip, tip - dir * h * 0.6f + side * h * 0.7f, stroke, colour);
    line(r, tip, tip - dir * h * 0.6f - side * h * 0.7f, stroke, colour);
}

/// A label's pixel icon about a point (side `size`); false when it has none.
bool icon(Renderer& r, std::string_view label, const Vec2& c, float size,
          float stroke, const Vec4& colour) {
    const float h = size / 2.0f;
    const Vec2 up{0.0f, -1.0f};
    if (label == "FIRE") {
        // A crosshair: four ticks and a dot.
        line(r, c + Vec2{-h, 0.0f}, c + Vec2{-h / 3.0f, 0.0f}, stroke, colour);
        line(r, c + Vec2{h / 3.0f, 0.0f}, c + Vec2{h, 0.0f}, stroke, colour);
        line(r, c + Vec2{0.0f, -h}, c + Vec2{0.0f, -h / 3.0f}, stroke, colour);
        line(r, c + Vec2{0.0f, h / 3.0f}, c + Vec2{0.0f, h}, stroke, colour);
        dot(r, c, stroke, colour);
        return true;
    }
    if (label == "JUMP") {
        chevron(r, c, h, up, stroke, colour);
        chevron(r, c + Vec2{0.0f, h * 0.6f}, h, up, stroke, colour);
        return true;
    }
    if (label == "WPN+") {
        chevron(r, c, h, Vec2{1.0f, 0.0f}, stroke, colour);
        return true;
    }
    if (label == "WPN-") {
        chevron(r, c, h, Vec2{-1.0f, 0.0f}, stroke, colour);
        return true;
    }
    if (label == TouchView::pause_label) {
        r.fill_rect(RectF{c.x - h * 0.6f, c.y - h, h * 0.4f, 2.0f * h}, colour);
        r.fill_rect(RectF{c.x + h * 0.2f, c.y - h, h * 0.4f, 2.0f * h}, colour);
        return true;
    }
    return false;
}

/// The bright corners of a box (the HUD's bracket look).
void brackets(Renderer& r, const RectF& a, float stroke) {
    const float arm = arm_part * a.width;
    struct Corner {
        float x;
        float y;
        float dx;
        float dy;
    };
    const std::array<Corner, 4> corners{{{a.left(), a.top(), 1.0f, 1.0f},
                                         {a.right(), a.top(), -1.0f, 1.0f},
                                         {a.left(), a.bottom(), 1.0f, -1.0f},
                                         {a.right(), a.bottom(), -1.0f, -1.0f}}};
    for (const Corner& k : corners) {
        r.fill_rect(span(k.x, k.y, k.dx * arm, k.dy * stroke), bracket);
        r.fill_rect(span(k.x, k.y, k.dx * stroke, k.dy * arm), bracket);
    }
}

/// A filled circle of horizontal strips.
void disc(Renderer& r, const Vec2& c, float radius, const Vec4& colour) {
    const float strip = 2.0f * radius / static_cast<float>(disc_strips);
    for (int i = 0; i < disc_strips; ++i) {
        const float y = -radius + (static_cast<float>(i) + 0.5f) * strip;
        const float half = std::sqrt(std::max(radius * radius - y * y, 0.0f));
        r.fill_rect(RectF{c.x - half, c.y + y - strip / 2.0f, 2.0f * half, strip},
                    colour);
    }
}

}  // namespace

void TouchView::draw(Renderer& renderer,
                     retroeng::platform::TouchControls& touch,
                     const Vec2& screen, BitmapFont* font) {
    if (touch.tap_only()) {
        return;
    }

    const float unit = unit_of(screen);
    const float stroke = line_of(touch, unit);
    for (const retroeng::platform::TouchButton& b : touch.layout(screen)) {
        const retroeng::platform::RectF& a = b.area;
        const RectF area{a.x * unit, a.y * unit, a.width * unit,
                         a.height * unit};
        button(renderer, area, b.label,
               touch.is_held(b.action) ? Shade::Held : Shade::Idle, font,
               stroke, unit);
    }

    const auto [centre, knob] = stick_drawn(touch, screen);
    stick(renderer, centre, knob, touch.stick_radius(screen) * unit, stroke,
          touch.stick() ? Shade::Held : Shade::Idle);
}

std::pair<Vec2, Vec2> TouchView::stick_drawn(
    const retroeng::platform::TouchControls& touch, const Vec2& screen) {
    const float unit = unit_of(screen);
    const float radius = touch.stick_radius(screen);
    const Vec2 home = touch.stick_home(screen).value_or(TouchLayout::centre(
        TouchLayout::stick_default(), screen, touch.button_side(screen)));
    const Vec2 centre = touch.stick().value_or(home);
    Vec2 knob = centre;
    const std::optional<Vec2> at = touch.stick_at();
    const std::optional<Vec2> stick_at = touch.stick();
    if (at && stick_at) {
        const Vec2 push = *at - *stick_at;
        knob = push.length() > radius ? *stick_at + normalize(push) * radius
                                      : *at;
    }

    return {centre * unit, knob * unit};
}

void TouchView::button(Renderer& renderer, const RectF& area,
                       const std::string& label, Shade shade, BitmapFont* font,
                       float line, float unit) {
    const Vec4& back = shade == Shade::Held       ? held_fill
                       : shade == Shade::Selected ? selected_fill
                                                  : fill;
    renderer.fill_rect(area, back);
    renderer.frame_rect(area, line, edge);
    brackets(renderer, area, line);

    const Vec4& colour = shade == Shade::Idle ? ink : held_ink;
    const Vec2 centre{area.x + area.width / 2.0f, area.y + area.height / 2.0f};
    const float size = icon_part * area.width;
    const bool drawn = icon(renderer, label,
                            centre - Vec2{0.0f, 0.08f * area.height}, size,
                            line * 1.5f, colour);
    if (font == nullptr || label == pause_label) {
        return;
    }

    // The word: big when there is no icon, small under it when there is;
    // never thinner than a line.
    const std::string_view word = word_of(label);
    const float room = drawn ? 0.16f : 0.3f;
    const float height = static_cast<float>(font->line_height());
    const float fit = std::min(
        area.width * 0.85f /
            std::max(static_cast<float>(font->measure(word)), 1.0f),
        area.height * room / height);
    const float pixel = std::max(line, std::round(fit / unit) * unit);
    const float y = drawn ? area.bottom() - 0.08f * area.height - height * pixel
                          : centre.y - height * pixel / 2.0f;
    retroeng::render::text_batcher::draw(renderer, *font, word,
                                         Vec2{centre.x, y}, pixel, colour,
                                         retroeng::render::TextAlign::centre);
}

void TouchView::stick(Renderer& renderer, const Vec2& centre, const Vec2& knob,
                      float radius, float line, Shade shade) {
    const float alpha = shade == Shade::Idle ? rest_alpha : 1.0f;
    const float size = 1.5f * line;
    for (int i = 0; i < ring_dots; ++i) {
        const float t =
            static_cast<float>(i) * tau / static_cast<float>(ring_dots);
        dot(renderer, centre + Vec2{std::cos(t), std::sin(t)} * radius, size,
            faded(bracket, alpha));
    }

    disc(renderer, centre, radius, faded(fill, alpha));
    const Vec4& knob_colour =
        shade == Shade::Selected ? selected_fill : held_fill;
    disc(renderer, knob, knob_part * radius,
         Vec4{knob_colour.x, knob_colour.y, knob_colour.z, held_fill.w * alpha});
}

}  // namespace skynet::hud
