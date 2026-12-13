// Port of SkyNet.Game/Hud/DosHud.Modern.cs: the MODERN HUD, the panel's
// read-outs as corner widgets over the full-frame view (ModernLayout), drawn
// with the panel's own art, font and palette.

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

#include "retroeng/core/math.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/renderer.h"
#include "gameplay/hud/hud_font.h"
#include "ui/hud/dos_hud.h"

namespace skynet::hud {

using retroeng::Vec2;
using retroeng::Vec4;

namespace {

/// The boxes' backing and the gauges' trough: dark, the scene showing through.
constexpr retroeng::Vec4 backing{0.02f, 0.03f, 0.04f, 0.45f};
constexpr retroeng::Vec4 trough{0.0f, 0.0f, 0.0f, 0.6f};
constexpr float edge_alpha = 0.3f;
constexpr float caption_dim = 0.7f;

bool is_blank(const std::string& text) {
    return std::all_of(text.begin(), text.end(), [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    });
}

}  // namespace

void DosHud::draw_modern(const HudState& s, const HudText& text,
                         const Frame& f, const RectF& avoid) {
    const ModernLayout layout =
        ModernLayout::for_size(f.width, f.height, px_per_mm_);
    const Vec4 text_colour = art_->colour(text_index);
    Vec4 edge = text_colour;
    edge.w = edge_alpha;
    draw_compass(s, layout, f, edge);

    // RADCOUNT's SAFE / CAUTION / DANGER, as on the panel.
    const std::vector<HudImage>& rad = art_->cel("RADCOUNT.CFA");
    if (!rad.empty()) {
        const int frame = std::min(
            HudFormat::rad_frame(s.radiation),
            static_cast<int>(rad.size()) - 1);
        blit(&rad[static_cast<std::size_t>(frame)],
             canvas(layout.rad(), f));
    }

    // The gauges: the panel's two bars with captions and a value in percent
    // (DOS shows none).
    retroeng::render::BitmapFont* const font = text_font();
    const int tp = layout.text_pixel(text_grid());
    gauge_row(s.vehicle != HudVehicle::None ? "HULL" : "ARMOR", s.armour,
              layout.armour(), layout, f);
    gauge_row("HEALTH", s.health / std::max(s.max_health, 1.0f),
              layout.health(), layout, f);

    // The icons in their boxes, the counts in their bottom-right corner (as
    // the panel's).
    const std::optional<std::string> secondary =
        s.secondary_record >= 0
            ? HudFormat::secondary_count(s.secondary_ammo)
            : std::nullopt;
    icon_box(art_->weapon_icon(s.secondary_record), secondary,
             layout.thrown(), layout, f, edge);
    icon_box(art_->weapon_icon(s.primary_record),
             HudFormat::primary_count(s.primary_ammo), layout.primary(),
             layout, f, edge);

    // The message window, only while it has text: every typed line, the box
    // growing upward to under the crosshair; past that the newest lines,
    // scrolling as the panel's window does.
    const std::vector<std::string>& typed = text.typed;
    const bool blank = std::all_of(typed.begin(), typed.end(), is_blank);
    if (font == nullptr || blank) {
        return;
    }

    const float pitch =
        static_cast<float>(font->line_height() + 1) * static_cast<float>(tp);
    const float width = static_cast<float>(messages_.wrap_width()) *
                        static_cast<float>(tp);
    const int rows = std::min(
        static_cast<int>(typed.size()),
        layout.message_rows(width, pitch, static_cast<float>(tp), avoid));
    const int first = static_cast<int>(typed.size()) - rows;
    const RectF box = layout.messages(
        Vec2{width, static_cast<float>(rows) * pitch -
                       static_cast<float>(tp)},
        avoid);
    renderer_.fill_rect(canvas(box, f), backing);
    renderer_.frame_rect(canvas(box, f),
                         static_cast<float>(layout.unit) * f.unit, edge);
    const float pad = static_cast<float>(ModernLayout::message_pad) *
                      static_cast<float>(layout.unit);
    for (int i = 0; i < rows; ++i) {
        say(*font, typed[static_cast<std::size_t>(first + i)],
            Vec2{box.x + pad, box.y + pad + static_cast<float>(i) * pitch}, tp,
            f, text_colour);
    }
}

void DosHud::draw_compass(const HudState& s, const ModernLayout& layout,
                          const Frame& f, const Vec4& edge) {
    if (s.bearing < 0) {
        return;
    }

    const HudImage* compass = art_->image("COMPASS.IMG");
    if (compass == nullptr) {
        return;
    }

    const RectF r = layout.compass();
    const float k = static_cast<float>(compass->width) /
                    static_cast<float>(HudFormat::compass_ribbon);
    const RectF src{-static_cast<float>(HudFormat::compass_scroll(s.bearing)) *
                        k,
                    0.0f, static_cast<float>(HudFormat::compass_window) * k,
                    static_cast<float>(compass->height)};
    const float u = static_cast<float>(layout.unit);
    const RectF frame{r.x - u, r.y - u, r.width + 2.0f * u,
                      r.height + 2.0f * u};
    renderer_.fill_rect(canvas(frame, f), backing);
    renderer_.draw_image(compass->handle, art_->palette(), compass->size(),
                         src, canvas(r, f), Vec4::one());
    renderer_.frame_rect(canvas(frame, f), u * f.unit, edge);

    // The lubber mark: where the view faces, under the frame.
    const float mid = std::floor(r.x + r.width / 2.0f);
    renderer_.fill_rect(
        f.pixels(mid - static_cast<float>(layout.unit / 2), frame.bottom(),
                 static_cast<float>(std::max(layout.unit, 1)),
                 2.0f * static_cast<float>(layout.unit)),
        art_->colour(text_index));
}

void DosHud::gauge_row(std::string_view caption, float fraction,
                       const RectF& row, const ModernLayout& layout,
                       const Frame& f) {
    const float v = std::isnan(fraction)
                        ? 0.0f
                        : std::clamp(fraction, 0.0f, 1.0f);
    const Vec4 text_colour = art_->colour(text_index);
    if (retroeng::render::BitmapFont* font = text_font()) {
        const int tp = layout.text_pixel(text_grid());
        const float y =
            row.y + std::floor(
                        (row.height - static_cast<float>(font->line_height()) *
                                          static_cast<float>(tp)) /
                        2.0f);
        Vec4 dim = text_colour * caption_dim;
        dim.w = 1.0f;
        say(*font, caption, Vec2{row.x, y}, tp, f, dim);
        const int percent =
            static_cast<int>(std::nearbyint(v * 100.0f));
        say(*font, std::to_string(percent),
            Vec2{row.x + static_cast<float>(ModernLayout::value_right) *
                             static_cast<float>(layout.unit),
                 y},
            tp, f, text_colour, retroeng::render::TextAlign::right);
    }

    const RectF bar = layout.bar(row);
    renderer_.fill_rect(canvas(bar, f), trough);
    float filled =
        static_cast<float>(std::nearbyint(bar.width * v));
    if (v > 0.0f && filled < 1.0f) {
        filled = 1.0f;
    }

    if (filled > 0.0f) {
        if (const HudImage* art = art_->image("PANELBAR.IMG")) {
            const RectF src{
                0.0f, 0.0f,
                static_cast<float>(art->width) * filled / bar.width,
                static_cast<float>(art->height)};
            RectF target = bar;
            target.width = filled;
            renderer_.draw_image(art->handle, art_->palette(), art->size(),
                                 src, canvas(target, f), Vec4::one());
        }
    }
}

void DosHud::icon_box(const HudImage* icon,
                      const std::optional<std::string>& count,
                      const RectF& box, const ModernLayout& layout,
                      const Frame& f, const Vec4& edge) {
    renderer_.fill_rect(canvas(box, f), backing);
    renderer_.frame_rect(canvas(box, f),
                         static_cast<float>(layout.unit) * f.unit, edge);
    blit(icon, canvas(box, f));
    if (!count) {
        return;
    }

    retroeng::render::BitmapFont* font = text_font();
    if (font == nullptr) {
        return;
    }

    const int tp = layout.text_pixel(text_grid());
    const Vec2 at{
        box.right() - 2.0f * static_cast<float>(layout.unit),
        box.bottom() - 2.0f * static_cast<float>(layout.unit) -
            static_cast<float>(font->line_height()) * static_cast<float>(tp)};
    say(*font, *count, at, tp, f, art_->colour(text_index),
        retroeng::render::TextAlign::right);
}

void DosHud::say(retroeng::render::BitmapFont& font, std::string_view text,
                 const Vec2& at, int pixel, const Frame& f,
                 const Vec4& colour, retroeng::render::TextAlign align) {
    retroeng::render::text_batcher::draw_shadowed(
        renderer_, font, dos_utf8(text),
        Vec2{static_cast<float>(std::nearbyint(at.x)),
             static_cast<float>(std::nearbyint(at.y))} *
            f.unit,
        static_cast<float>(pixel) * f.unit, colour,
        art_->colour(status_shadow_index), 1, align);
}

RectF DosHud::canvas(const RectF& r, const Frame& f) {
    return f.pixels(r.x, r.y, r.width, r.height);
}

}  // namespace skynet::hud
