#include "ui/hud/dos_hud.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/material.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/vertex.h"
#include "gameplay/hud/hud_font.h"
#include "gameplay/hud/ui_metrics.h"

namespace skynet::hud {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::MeshHandle;
using retroeng::render::Vertex;

namespace {

// The 640 x 480 set's lines, and the width from which CROSHAIR.IMG is that
// set's art.
constexpr float hires_lines = 480.0f;
constexpr int hires_art_width = 100;

// The satchel countdown's and the lock's colour (0x1381a2 passes 0x20408 to
// FUN_0012f7bb: colour 8, FONT0004, centred).
constexpr int countdown_index = 0x08;
// The countdown's bottom on DOS's screen: y 158 of a view that ends at 160.
constexpr int countdown_bottom = 158;
// The lock line's drop under the crosshair, in DOS pixels (0x126016).
constexpr int lock_drop = 8;

// DOS's on-foot aim (aim table 0x443ca) and the canvas height the port's
// crosshairs are sized for.
constexpr const char* dos_aim_image = "MDMAIM.IMG";
constexpr float crosshair_lines = 720.0f;

}  // namespace

int DosHud::Frame::top() const {
    return height - DosHud::panel_pixels(width, height);
}

float DosHud::Frame::px_x(float x) const {
    return static_cast<float>(std::nearbyint(x * scale_x));
}

float DosHud::Frame::px_y(float y) const {
    return static_cast<float>(top()) +
           static_cast<float>(std::nearbyint(y * scale_y));
}

RectF DosHud::Frame::panel(float x, float y, float w, float h) const {
    const float l = px_x(x);
    const float t = px_y(y);
    const float r = px_x(x + w);
    const float b = px_y(y + h);
    return RectF{l * unit, t * unit, (r - l) * unit, (b - t) * unit};
}

Vec2 DosHud::Frame::panel_point(float x, float y) const {
    return Vec2{px_x(x) * unit, px_y(y) * unit};
}

RectF DosHud::Frame::pixels(float x, float y, float w, float h) const {
    return RectF{x * unit, y * unit, w * unit, h * unit};
}

DosHud::DosHud(retroeng::render::Renderer& renderer,
               const formats::GameData& data, HudArtSet set)
    : renderer_(renderer),
      data_(data),
      font_(load_font(data, font_file_name(hud_text))),
      hi_font_(load_font(data, font_file_name(hi_res_font(hud_text)))),
      art_(std::make_unique<HudArt>(renderer, data, set)),
      messages_([this](char c) {
          retroeng::render::BitmapFont* font = text_font();
          return font ? dos_advance(*font, c) : 6;
      }) {
    messages_.sound_requested = [this](int id) {
        if (sound_requested) {
            sound_requested(id);
        }
    };
    apply_text_layout();
}

void DosHud::set_art_set(HudArtSet set) {
    if (set == art_->set()) {
        return;
    }
    load(set);
}

void DosHud::reload_art() { load(art_->set()); }

void DosHud::load(HudArtSet set) {
    art_ = std::make_unique<HudArt>(renderer_, data_, set);
    shape_.reset();
    shape_tried_ = false;
    apply_text_layout();
}

bool DosHud::hi_res_text() const {
    return art_->set() == HudArtSet::HiRes && hi_font_.has_value();
}

retroeng::render::BitmapFont* DosHud::text_font() {
    if (hi_res_text()) {
        return &*hi_font_;
    }
    return font_ ? &*font_ : nullptr;
}

int DosHud::text_grid() const { return hi_res_text() ? 2 : 1; }

int DosHud::text_scale(int width, int height) const {
    if (style_ == HudStyle::Modern) {
        return ModernLayout::for_size(width, height, px_per_mm_)
            .text_pixel(text_grid());
    }
    return hi_res_text() ? hi_res_pixel_scale(width, height)
                         : pixel_scale(width, height);
}

int DosHud::message_lines(int box_rows, int line_height) {
    return (box_rows - (line_height + 1)) / (line_height + 1) + 1;
}

int DosHud::pixel_scale(int width, int height) {
    return std::max(1, static_cast<int>(std::round(std::min(
                                     panel_scale_x(width),
                                     panel_scale_y(width, height)))));
}

int DosHud::hi_res_pixel_scale(int width, int height) {
    return std::max(
        1, static_cast<int>(std::round(
               std::min(panel_scale_x(width), panel_scale_y(width, height)) *
               0.5f)));
}

int DosHud::bottom_pixels(int width, int height) const {
    if (style_ == HudStyle::Modern) {
        return height - static_cast<int>(
                            std::floor(ModernLayout::for_size(width, height,
                                                              px_per_mm_)
                                           .plate()
                                           .top()));
    }
    return panel_pixels(width, height);
}

int DosHud::set_x(int x) const { return hi_res_text() ? hi_res_x(x) : x; }

int DosHud::set_y(int y) const { return hi_res_text() ? hi_res_y(y) : y; }

void DosHud::apply_text_layout() {
    retroeng::render::BitmapFont* font = text_font();
    messages_.set_layout(
        [this](char c) {
            retroeng::render::BitmapFont* current = text_font();
            return current ? dos_advance(*current, c) : 6;
        },
        set_x(MessageBox::wrap_px),
        message_lines(set_y(message_box_rows),
                      font ? font->line_height() : 5));
}

Vec2 DosHud::panel_at(int x, int y) const {
    const int top = set_y(screen_height - panel_height);
    return Vec2{
        static_cast<float>(x * screen_width) /
            static_cast<float>(set_x(screen_width)),
        static_cast<float>(y - top) * static_cast<float>(panel_height) /
            static_cast<float>(set_y(screen_height) - top)};
}

void DosHud::clear_messages() {
    messages_.clear();
    status_.clear();
}

void DosHud::tick(float seconds) {
    messages_.tick(seconds);
    status_.tick(seconds);
}

void DosHud::capture(HudText& text) const {
    text.messages = messages_.text();
    text.typed = messages_.typed();
    text.status.clear();
    text.status.reserve(status_.entries().size());
    for (const StatusEntry& entry : status_.entries()) {
        text.status.emplace_back(entry.text, entry.colour);
    }
}

void DosHud::draw(const HudState& state, int width, int height) {
    capture(text_);
    draw(state, text_, width, height, RectF{}, style_, px_per_mm_);
}

void DosHud::draw(const HudState& state, const HudText& text, int width,
                  int height, const RectF& avoid, HudStyle style,
                  float px_per_mm) {
    style_ = style;
    px_per_mm_ = px_per_mm;
    if (width <= 0 || height <= 0) {
        return;
    }

    if (font_) {
        font_->upload(renderer_);
    }
    if (hi_font_) {
        hi_font_->upload(renderer_);
    }

    const int scale = text_scale(width, height);
    const Frame frame{retroeng::render::Renderer::canvas_height /
                          static_cast<float>(height),
                      scale, panel_scale_x(width), panel_scale_y(width, height),
                      width, height};
    if (!state.crosshair_hidden) {
        draw_crosshair(state, frame);
        draw_lock(state, frame);
    }

    if (!state.panel_hidden &&
        style_ == HudStyle::Modern) {
        draw_modern(state, text, frame, avoid);
    } else if (!state.panel_hidden) {
        draw_panel(state, text, frame);
    }

    draw_status(text, frame);
    draw_countdown(state, frame);
}

void DosHud::draw_panel(const HudState& s, const HudText& text,
                        const Frame& f) {
    const Vec4 black{0.0f, 0.0f, 0.0f, 1.0f};
    renderer_.fill_rect(
        f.pixels(0.0f, static_cast<float>(f.top()),
                 static_cast<float>(f.width),
                 static_cast<float>(f.height - f.top())),
        black);

    // Icons first, PANEL0 over them.
    const int secondary = s.secondary_record;
    blit(art_->weapon_icon(s.primary_record), f.panel(50.0f, 20.0f, 83.0f, 17.0f));
    blit(art_->weapon_icon(secondary), f.panel(3.0f, 20.0f, 39.0f, 17.0f));
    blit(art_->image("PANEL0.IMG"),
         f.panel(0.0f, 0.0f, static_cast<float>(screen_width),
                 static_cast<float>(panel_height)));

    // The counts: right-aligned at x 128 and x 38, row 191 (FUN_00132654:
    // [0x524a1], [0x524b9] and row [0x524ad] + the panel origin (0,160),
    // scaled in the hi-res text).
    const Vec4 text_colour = art_->colour(text_index);
    // Low set: square font pixels at the whole text scale. Hi-res text: on the
    // 640 x 96 art's own grid, as DOS draws it: a whole-number half pixel
    // across, the art's row pitch (the panel's 40 rows hold 96) down, so the
    // lines land on DOS's rows (12 a line, 6 in the box).
    Vec2 pixel;
    if (hi_res_text()) {
        pixel = Vec2{static_cast<float>(f.scale),
                     f.scale_y * static_cast<float>(panel_height) /
                         static_cast<float>(set_y(screen_height) -
                                            set_y(screen_height - panel_height))} *
                f.unit;
    } else {
        pixel = Vec2{static_cast<float>(f.scale) * f.unit,
                     static_cast<float>(f.scale) * f.unit};
    }

    if (retroeng::render::BitmapFont* font = text_font()) {
        if (const auto p = HudFormat::primary_count(s.primary_ammo)) {
            const Vec2 at = panel_at(set_x(128), set_y(191));
            retroeng::render::text_batcher::draw(
                renderer_, *font, *p, f.panel_point(at.x, at.y), pixel,
                text_colour, retroeng::render::TextAlign::right);
        }

        if (secondary >= 0) {
            if (const auto q = HudFormat::secondary_count(s.secondary_ammo)) {
                const Vec2 at = panel_at(set_x(38), set_y(191));
                retroeng::render::text_batcher::draw(
                    renderer_, *font, *q, f.panel_point(at.x, at.y), pixel,
                    text_colour, retroeng::render::TextAlign::right);
            }
        }
    }

    // RADCOUNT.CFA at (50,165).
    const std::vector<HudImage>& rad = art_->cel("RADCOUNT.CFA");
    if (!rad.empty()) {
        const int frame = std::min(
            HudFormat::rad_frame(s.radiation),
            static_cast<int>(rad.size()) - 1);
        blit(&rad[static_cast<std::size_t>(frame)],
             f.panel(50.0f, 5.0f, 41.0f, 10.0f));
    }

    // COMPASS.IMG through the 37 px window at (96,163).
    if (s.bearing >= 0) {
        if (const HudImage* compass = art_->image("COMPASS.IMG")) {
            const float k = static_cast<float>(compass->width) /
                            static_cast<float>(HudFormat::compass_ribbon);
            const RectF src{-static_cast<float>(
                                HudFormat::compass_scroll(s.bearing)) *
                                k,
                            0.0f,
                            static_cast<float>(HudFormat::compass_window) * k,
                            static_cast<float>(compass->height)};
            renderer_.draw_image(
                compass->handle, art_->palette(), compass->size(), src,
                f.panel(96.0f, 3.0f,
                        static_cast<float>(HudFormat::compass_window), 14.0f),
                Vec4::one());
        }
    }

    // The gauges: health (172,185), armour or hull (172,169).
    const float max_health = std::max(s.max_health, 1.0f);
    gauge(s.health / max_health, 25, f);
    gauge(s.armour, 9, f);

    // The message window: from (219,164) scaled, a line the font's height + 1.
    if (retroeng::render::BitmapFont* font = text_font()) {
        const std::vector<std::string>& lines = text.messages;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const Vec2 at = panel_at(
                set_x(219),
                set_y(164) + (font->line_height() + 1) *
                                 static_cast<int>(i));
            retroeng::render::text_batcher::draw(
                renderer_, *font, dos_utf8(lines[i]),
                f.panel_point(at.x, at.y), pixel,
                text_colour);
        }
    }
}

void DosHud::gauge(float fraction, int y, const Frame& f) {
    constexpr int x = 172;
    constexpr int h = 5;
    constexpr int w = HudFormat::bar_width;
    const int filled = HudFormat::bar_fill(fraction);
    if (filled > 0) {
        if (const HudImage* bar = art_->image("PANELBAR.IMG")) {
            const float k = static_cast<float>(bar->width) /
                            static_cast<float>(w);
            renderer_.draw_image(
                bar->handle, art_->palette(), bar->size(),
                RectF{0.0f, 0.0f, static_cast<float>(filled) * k,
                      static_cast<float>(bar->height)},
                f.panel(static_cast<float>(x), static_cast<float>(y),
                        static_cast<float>(filled), static_cast<float>(h)),
                Vec4::one());
        }
    }

    if (filled < w) {
        renderer_.fill_rect(
            f.panel(static_cast<float>(x + filled), static_cast<float>(y),
                    static_cast<float>(w - filled), static_cast<float>(h)),
            art_->colour(empty_bar_index));
    }
}

void DosHud::draw_status(const HudText& text, const Frame& f) {
    retroeng::render::BitmapFont* font = text_font();
    if (font == nullptr || text.status.empty()) {
        return;
    }

    // Over the view, not in the panel: free to grow to the screen's minimum.
    const float pixel =
        static_cast<float>(UiMetrics::text_pixel(f.scale, font->line_height(),
                                                 px_per_mm_)) *
        f.unit;
    int i = 0;
    for (const auto& [line, colour] : text.status) {
        const int y = StatusQueue::line_y(i++, font->line_height());
        retroeng::render::text_batcher::draw_shadowed(
            renderer_, *font, dos_utf8(line),
            Vec2{static_cast<float>(StatusQueue::line_x) * pixel,
                 static_cast<float>(y) * pixel},
            pixel, art_->colour(colour), art_->colour(status_shadow_index));
    }
}

// The satchel's countdown (0x1381a2): centred at x 160, its bottom at y 158
// of a view that ends at 160, i.e. 2 px over the view's bottom edge, in the
// status lines' 0x7F shadow at +1,+1.
void DosHud::draw_countdown(const HudState& s, const Frame& f) {
    retroeng::render::BitmapFont* font = text_font();
    const std::optional<std::string> line = HudFormat::countdown(s.countdown);
    if (font == nullptr || !line) {
        return;
    }

    // The view's bottom: over the panel, or the screen's when F6 hid it.
    const int bottom =
        f.height - (s.panel_hidden ? 0 : bottom_pixels(f.width, f.height));
    const int lift = set_y(screen_height - panel_height) -
                     set_y(countdown_bottom) + font->line_height();
    const float pixel =
        static_cast<float>(UiMetrics::text_pixel(f.scale, font->line_height(),
                                                 px_per_mm_)) *
        f.unit;
    const Vec2 at{std::floor(static_cast<float>(f.width) * 0.5f) * f.unit,
                  static_cast<float>(bottom) * f.unit -
                      static_cast<float>(lift) * pixel};
    retroeng::render::text_batcher::draw_shadowed(
        renderer_, *font, *line, at, pixel, art_->colour(countdown_index),
        art_->colour(status_shadow_index), 1,
        retroeng::render::TextAlign::centre);
}

// The crosshair's centre in screen pixels.
Vec2 DosHud::aim_at(const HudState& s, const Frame& f) const {
    const Vec2 c = s.aim_point ? *s.aim_point
                               : view_centre(f.width, f.height,
                                             s.panel_hidden ? HudStyle::Modern
                                                            : style_);
    return Vec2{static_cast<float>(std::nearbyint(c.x)),
                static_cast<float>(std::nearbyint(c.y))};
}

// The rocket's lock (0x126016): HudState::lock centred 8 DOS pixels under the
// crosshair, colour 8 in FONT0004 with the status shadow (0x20408); on foot
// only.
void DosHud::draw_lock(const HudState& s, const Frame& f) {
    retroeng::render::BitmapFont* font = text_font();
    if (font == nullptr || !s.lock || s.vehicle != HudVehicle::None) {
        return;
    }

    const Vec2 c = aim_at(s, f);
    const float pixel =
        static_cast<float>(UiMetrics::text_pixel(f.scale, font->line_height(),
                                                 px_per_mm_)) *
        f.unit;
    const Vec2 at{c.x * f.unit,
                  c.y * f.unit + static_cast<float>(set_y(lock_drop)) * pixel};
    retroeng::render::text_batcher::draw_shadowed(
        renderer_, *font, dos_utf8(*s.lock), at, pixel,
        art_->colour(countdown_index),
        art_->colour(status_shadow_index), 1,
        retroeng::render::TextAlign::centre);
}

void DosHud::draw_crosshair(const HudState& s, const Frame& f) {
    const Vec2 c = aim_at(s, f);
    if (s.vehicle != HudVehicle::None && draw_reticle(c, f)) {
        return;
    }

    switch (s.crosshair) {
        case CrosshairStyle::Dos:
            if (draw_dos_aim(c, f)) {
                return;
            }
            break;
        case CrosshairStyle::Dot:
            draw_dot(c, f);
            return;
        case CrosshairStyle::Cross:
            draw_cross(c, f);
            return;
        case CrosshairStyle::Current:
            break;
    }

    // On foot: the Godot port's small cross (gap 4, arms 8 on its 720-line
    // canvas) with a shadow.
    const float k =
        std::max(1.0f, static_cast<float>(
                           std::nearbyint(static_cast<float>(f.height) /
                                          crosshair_lines)));
    const float gap = 4.0f * k;
    const float len = 8.0f * k;
    const auto arm = [&](const Vec4& colour, float off, float thick) {
        const float half = std::floor(thick * 0.5f);
        renderer_.fill_rect(
            f.pixels(c.x + gap + off, c.y - half + off, len, thick), colour);
        renderer_.fill_rect(
            f.pixels(c.x - gap - len + off, c.y - half + off, len, thick),
            colour);
        renderer_.fill_rect(
            f.pixels(c.x - half + off, c.y + gap + off, thick, len), colour);
        renderer_.fill_rect(
            f.pixels(c.x - half + off, c.y - gap - len + off, thick, len),
            colour);
    };

    arm(foot_shadow, 2.0f * k, k);
    arm(foot_colour, 0.0f, k);
    renderer_.fill_rect(f.pixels(c.x - k, c.y - k, 2.0f * k, 2.0f * k),
                        foot_colour);
}

// DOS's MDMAIM.IMG in its own colours, blown up by a whole number (the low
// set's art is drawn for 200 lines, the 640 x 480 art for 480); false when
// the art is missing.
bool DosHud::draw_dos_aim(const Vec2& c, const Frame& f) {
    const HudImage* art = art_->image(dos_aim_image);
    if (art == nullptr) {
        return false;
    }

    const float lines =
        art->from_hires ? hires_lines : static_cast<float>(screen_height);
    const float n = std::max(
        1.0f, static_cast<float>(
                  std::nearbyint(static_cast<float>(f.height) / lines)));
    const float w = static_cast<float>(art->width) * n;
    const float h = static_cast<float>(art->height) * n;
    blit(art, f.pixels(static_cast<float>(std::nearbyint(c.x - w * 0.5f)),
                       static_cast<float>(std::nearbyint(c.y - h * 0.5f)), w,
                       h));
    return true;
}

// DOT: a 3-pixel square (720 lines) in a one-pixel shadow ring.
void DosHud::draw_dot(const Vec2& c, const Frame& f) {
    const float k =
        std::max(1.0f, static_cast<float>(
                           std::nearbyint(static_cast<float>(f.height) /
                                          crosshair_lines)));
    const float size = 3.0f * k;
    const float half = std::floor(size * 0.5f);
    renderer_.fill_rect(f.pixels(c.x - half - k, c.y - half - k,
                                 size + 2.0f * k, size + 2.0f * k),
                        foot_shadow);
    renderer_.fill_rect(f.pixels(c.x - half, c.y - half, size, size),
                        foot_colour);
}

// CROSS: four 2-pixel lines (720 lines), 7 long round a 6-pixel gap, each in
// a one-pixel shadow ring; no centre mark, so the target stays visible.
void DosHud::draw_cross(const Vec2& c, const Frame& f) {
    const float k =
        std::max(1.0f, static_cast<float>(
                           std::nearbyint(static_cast<float>(f.height) /
                                          crosshair_lines)));
    const float gap = 6.0f * k;
    const float len = 7.0f * k;
    const float thick = 2.0f * k;
    const float half = k;
    const auto arms = [&](const Vec4& colour, float grow) {
        const float l = len + 2.0f * grow;
        const float t = thick + 2.0f * grow;
        renderer_.fill_rect(
            f.pixels(c.x + gap - grow, c.y - half - grow, l, t), colour);
        renderer_.fill_rect(
            f.pixels(c.x - gap - len - grow, c.y - half - grow, l, t),
            colour);
        renderer_.fill_rect(
            f.pixels(c.x - half - grow, c.y + gap - grow, t, l), colour);
        renderer_.fill_rect(
            f.pixels(c.x - half - grow, c.y - gap - len - grow, t, l),
            colour);
    };

    arms(foot_shadow, k);
    arms(foot_colour, 0.0f);
}

ReticleDraw DosHud::reticle_draw_for(HudArtSet set, HudStyle style,
                                     HiresArt hires) {
    return hires == HiresArt::Present &&
                   (set == HudArtSet::HiRes || style == HudStyle::Modern)
               ? ReticleDraw::Vectors
               : ReticleDraw::ScaledArt;
}

bool DosHud::draw_reticle(const Vec2& c, const Frame& f) {
    ReticleShape* reticle = shape();
    if (reticle_draw_for(art_->set(), style_,
                         reticle != nullptr ? HiresArt::Present
                                            : HiresArt::Missing) ==
        ReticleDraw::Vectors) {
        draw_shape(*reticle, c,
                   static_cast<float>(f.height) / hires_lines, f);
        return true;
    }

    const HudImage* art = art_->image("CROSHAIR.IMG");
    if (art == nullptr) {
        return false;
    }

    const float unit = art->width >= hires_art_width ? hires_lines : 200.0f;
    const HudImage* mask = art_->mask("CROSHAIR.IMG");
    if (mask == nullptr) {
        return false;
    }

    const float n = std::max(
        1.0f, static_cast<float>(std::nearbyint(
                  static_cast<float>(f.height) / unit)));
    const float w = static_cast<float>(mask->width) * n;
    const float h = static_cast<float>(mask->height) * n;
    const RectF target = f.pixels(
        static_cast<float>(std::nearbyint(c.x - w * 0.5f)),
        static_cast<float>(std::nearbyint(c.y - h * 0.5f)), w, h);
    renderer_.draw_image(
        mask->handle, art_->mask_palette(), mask->size(),
        RectF{0.0f, 0.0f, static_cast<float>(mask->width),
              static_cast<float>(mask->height)},
        target, reticle_colour);
    return true;
}

// The 640 x 480 CROSHAIR.IMG's shape, read once (nullptr: no hi-res art).
ReticleShape* DosHud::shape() {
    if (!shape_tried_) {
        shape_tried_ = true;
        const auto art = art_->hires_image("CROSHAIR.IMG");
        if (art && art->width() >= hires_art_width) {
            shape_ = ReticleShape::from(
                art->width(), art->height(), art->pixels().data(),
                art->pixels().size());
        }
    }

    return shape_ ? &*shape_ : nullptr;
}

void DosHud::draw_shape(const ReticleShape& reticle, const Vec2& c, float s,
                        const Frame& f) {
    for (const RectF& r : reticle.rects()) {
        const Vec2 a{static_cast<float>(std::nearbyint(c.x + r.x * s)),
                     static_cast<float>(std::nearbyint(c.y + r.y * s))};
        Vec2 b{static_cast<float>(
                   std::nearbyint(c.x + r.right() * s)),
               static_cast<float>(std::nearbyint(c.y + r.bottom() * s))};
        b.x = std::max(b.x, a.x + 1.0f);
        b.y = std::max(b.y, a.y + 1.0f);
        renderer_.fill_rect(f.pixels(a.x, a.y, b.x - a.x, b.y - a.y),
                            reticle_colour);
    }

    using retroeng::render::Material;
    using retroeng::render::RenderState;
    const Material material = Material::flat(reticle_colour,
                                             RenderState::overlay());
    const Mat4 screen = Mat4::create_orthographic_off_center(
        0.0f, renderer_.canvas_width(),
        retroeng::render::Renderer::canvas_height, 0.0f, 0.0f, 1.0f);
    for (const ReticleArc& arc : reticle.arcs()) {
        const float rad = arc.radius * s;
        const int steps = std::max(
            8, static_cast<int>(std::ceil((arc.to - arc.from) * rad / 3.0f)));
        MeshHandle mesh;
        int first = 0;
        Vertex* vertices = renderer_.stream(steps * 6, mesh, first);
        if (vertices == nullptr) {
            return;
        }

        const float inner = (rad - s * 0.5f) * f.unit;
        const float outer = (rad + s * 0.5f) * f.unit;
        const Vec2 centre{c.x * f.unit, c.y * f.unit};
        const auto at = [&](float angle, float r) {
            return Vec3{centre.x + std::cos(angle) * r,
                        centre.y + std::sin(angle) * r, 0.0f};
        };
        for (int i = 0; i < steps; ++i) {
            const float a0 =
                arc.from + (arc.to - arc.from) * static_cast<float>(i) /
                               static_cast<float>(steps);
            const float a1 =
                arc.from + (arc.to - arc.from) * static_cast<float>(i + 1) /
                               static_cast<float>(steps);
            Vertex* q = vertices + i * 6;
            q[0] = Vertex{at(a0, inner), Vec2{}};
            q[1] = Vertex{at(a0, outer), Vec2{}};
            q[2] = Vertex{at(a1, outer), Vec2{}};
            q[3] = Vertex{at(a0, inner), Vec2{}};
            q[4] = Vertex{at(a1, outer), Vec2{}};
            q[5] = Vertex{at(a1, inner), Vec2{}};
        }

        renderer_.draw(mesh, first, steps * 6, material, 0, screen);
    }
}

void DosHud::blit(const HudImage* image, const RectF& target) {
    if (image != nullptr) {
        renderer_.draw_image(
            image->handle, art_->palette(), image->size(),
            RectF{0.0f, 0.0f, static_cast<float>(image->width),
                  static_cast<float>(image->height)},
            target, Vec4::one());
    }
}

}  // namespace skynet::hud
