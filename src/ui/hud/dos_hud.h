#pragma once

// Port of SkyNet.Game/Hud/DosHud.cs and DosHud.Modern.cs: the HUD on the
// renderer's canvas, as FUN_00131fd4 draws it. CLASSIC lays DOS's 320 x 40
// panel across the bottom of the window (the weapon icons, the counts,
// RADCOUNT.CFA, COMPASS.IMG through its 37 px window, the PANELBAR gauges and
// the typed message window); MODERN draws the same read-outs as corner widgets
// over a full-frame view. Then the top-left status lines and the crosshair.
//
// Text is FONT0004 in the low set; the hi-res set draws it as DOS's 640 x 480
// HUD does (FONT0010 at half the low set's pixel).

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/rectangle.h"
#include "assets/hud_art.h"
#include "gameplay/hud/hud_layout.h"
#include "gameplay/hud/hud_state.h"
#include "gameplay/hud/message_box.h"
#include "ui/hud/modern_layout.h"
#include "ui/hud/reticle_shape.h"
#include "gameplay/hud/status_queue.h"
#include "gameplay/hud/text_layout.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::hud {

/// The HUD's text for one frame (capture()), pooled: drawn on another thread
/// while the next tick runs.
struct HudText {
    std::vector<std::string> messages;
    std::vector<std::string> typed;
    std::vector<std::pair<std::string, std::uint8_t>> status;
};

class DosHud {
public:
    static constexpr int screen_width = hud::screen_width;
    static constexpr int screen_height = hud::screen_height;
    static constexpr int panel_height = hud::panel_height;

    /// Palette indices: the counts and messages, the empty gauge, the usual
    /// status line colour (each line carries its own) and the status shadow.
    static constexpr int text_index = 0xB7;
    static constexpr int empty_bar_index = 0x7A;
    static constexpr int status_index = 0xB3;
    static constexpr int status_shadow_index = 0x7F;

    /// The crosshair colours of the Godot port (crosshair.gd).
    inline static constexpr retroeng::Vec4 foot_colour{0.55f, 1.0f, 0.65f,
                                                       0.85f};
    inline static constexpr retroeng::Vec4 foot_shadow{0.0f, 0.0f, 0.0f,
                                                       0.6f};
    inline static constexpr retroeng::Vec4 reticle_colour{0.40f, 0.95f, 0.45f,
                                                          0.9f};

    /// The message box's rows on the 320 x 200 screen ((218,163)-(317,196)).
    static constexpr int message_box_rows = 196 - 163;

    DosHud(retroeng::render::Renderer& renderer,
           const formats::GameData& data,
           HudArtSet set = HudArtSet::LowRes);

    DosHud(const DosHud&) = delete;
    DosHud& operator=(const DosHud&) = delete;

    /// The style of the last draw(): CLASSIC, DOS's panel; MODERN, corner
    /// widgets over a full-frame view. Draw side (the frame-build thread).
    HudStyle style() const { return style_; }

    /// Sound ids the HUD asks for (0x51 when a message starts).
    std::function<void(int)> sound_requested;

    MessageBox& messages() { return messages_; }
    const MessageBox& messages() const { return messages_; }
    StatusQueue& status() { return status_; }
    const StatusQueue& status() const { return status_; }

    /// The art set; changing it reloads the images.
    HudArtSet art_set() const { return art_->set(); }
    void set_art_set(HudArtSet set);

    /// Makes the art set's images again (a renderer scope released them: the
    /// set was changed while a level's scope was open).
    void reload_art();

    /// FONT0004, the low set's HUD font (null when the data lacks it).
    retroeng::render::BitmapFont* font() { return font_ ? &*font_ : nullptr; }

    /// The font the HUD text is drawn in: FONT0010 in the hi-res set (FONT0004
    /// when the data lacks it), FONT0004 otherwise.
    retroeng::render::BitmapFont* text_font();

    /// <see cref="TextFont"/> pixels per DOS 320 x 200 pixel: 2 on the hi-res
    /// text's 640 x 480 grid (FUN_0012ad2e), else 1.
    int text_grid() const;

    /// Screen pixels per text-font pixel: the status lines' scale (other HUD
    /// text over the view uses it too).
    int text_scale(int width, int height) const;

    /// The art set's palette colour `index` (the status lines' colours).
    retroeng::Vec4 colour(int index) const { return art_->colour(index); }

    /// DOS's 640 x 480 x of a 320 x 200 one (FUN_0012ad2e: x * 2).
    static int hi_res_x(int x) { return x * 2; }

    /// DOS's 640 x 480 y of a 320 x 200 one (FUN_0012ad2e: (y x 0x1333 +
    /// 0x400) >> 11, x 2.4 rounded).
    static int hi_res_y(int y) { return (y * 0x1333 + 0x400) >> 11; }

    /// Lines the message box holds: FUN_0012fb4c scrolls instead of starting a
    /// line once the next would pass `box_rows` - a line (a line = the font's
    /// height + 1).
    static int message_lines(int box_rows, int line_height);

    /// Screen pixels per DOS pixel across the panel: it spans the window.
    static float panel_scale_x(int width) {
        return hud::panel_scale_x(width);
    }

    /// Screen pixels per DOS pixel down the panel: as across, but the panel
    /// stays within 2/9 of the height (the Godot port's 160 of 720 lines).
    static float panel_scale_y(int width, int height) {
        return hud::panel_scale_y(width, height);
    }

    /// Screen pixels per font pixel (and the status line's DOS pixel): the
    /// nearest whole number to the panel's scale, so the bitmap fonts stay
    /// crisp.
    static int pixel_scale(int width, int height);

    /// Screen pixels per FONT0010 pixel in the hi-res set: half the low set's,
    /// a whole number so the font stays crisp.
    static int hi_res_pixel_scale(int width, int height);

    /// Screen pixels the panel covers at the bottom (0 in the MODERN HUD).
    static int panel_pixels(int width, int height,
                            HudStyle style = HudStyle::Classic) {
        return hud::panel_pixels(width, height, style);
    }

    /// The aim point DOS uses, (160, 80) of its screen: the middle of the view
    /// above the panel (the frame's middle in the MODERN HUD).
    static retroeng::Vec2 view_centre(
        int width, int height, HudStyle style = HudStyle::Classic) {
        return hud::view_centre(width, height, style);
    }

    /// Screen pixels at the bottom the HUD keeps for itself.
    int bottom_pixels(int width, int height) const;

    void show_hint(std::string_view text) { messages_.show_hint(text); }
    void show_objective(std::string_view text, bool play_sound = true) {
        messages_.show_objective(text, play_sound);
    }

    /// A top-left status line in palette index `colour` (FUN_0012f8f7's DL):
    /// 0xB3 pickups and most lines, 0x0C network events, 0x08 asides.
    void show_status(std::string_view text,
                     std::uint8_t colour = StatusQueue::white_colour,
                     float seconds = StatusQueue::default_seconds) {
        status_.push(text, colour, seconds);
    }

    /// A level start: the message window and the status lines empty.
    void clear_messages();

    /// Types the message window and ages the status lines (once per frame or
    /// tick).
    void tick(float seconds);

    /// Queues the HUD for a width x height pixel screen (the renderer's
    /// target).
    void draw(const HudState& state, int width, int height);

    /// Copies the message window's and the status lines' text into `text`, for
    /// a draw on another thread.
    void capture(HudText& text) const;

    /// Queues the HUD with the text caught by capture(); the MODERN HUD keeps
    /// its widgets off `avoid` (the touch buttons, screen pixels). `px_per_mm`
    /// is the screen's pixels per millimetre for the UI's minimum text
    /// (UiMetrics::px_per_mm; 0: none): the MODERN HUD's widgets and the
    /// status lines grow with it. Both come with the frame, so the simulation
    /// never shares them with the build thread.
    void draw(const HudState& state, const HudText& text, int width,
              int height, const retroeng::render::RectF& avoid,
              HudStyle style, float px_per_mm);

    /// The vehicle reticle as vectors at the frame's resolution wherever the
    /// 640 x 480 art is there, but in the low set's CLASSIC HUD: DOS's own
    /// pixels blown up.
    static ReticleDraw reticle_draw_for(HudArtSet set, HudStyle style,
                                        HiresArt hires);

private:
    /// Canvas units per pixel, the text scale, the panel's scales and the
    /// screen's size.
    struct Frame {
        float unit = 1.0f;
        int scale = 1;
        float scale_x = 1.0f;
        float scale_y = 1.0f;
        int width = 0;
        int height = 0;

        int top() const;
        float px_x(float x) const;
        float px_y(float y) const;
        /// A rectangle of the panel (DOS pixels, y from the panel's top) on the
        /// canvas, its edges on whole pixels.
        retroeng::render::RectF panel(float x, float y, float w,
                                      float h) const;
        retroeng::Vec2 panel_point(float x, float y) const;
        /// A rectangle in screen pixels on the canvas.
        retroeng::render::RectF pixels(float x, float y, float w,
                                       float h) const;
    };

    /// The hi-res set with FONT0010 present: text at DOS's 640 x 480
    /// positions.
    bool hi_res_text() const;
    void load(HudArtSet set);
    /// The message box's wrap and line count for the text font (FUN_0012fa3d
    /// wraps to 0x62 scaled; FUN_0012fb4c holds the box's 33 rows scaled).
    void apply_text_layout();
    int set_x(int x) const;
    int set_y(int y) const;
    /// A point of the HUD's screen (320 x 200, or 640 x 480 in the hi-res
    /// text) in the panel's 320 x 40.
    retroeng::Vec2 panel_at(int x, int y) const;

    void draw_panel(const HudState& state, const HudText& text,
                    const Frame& frame);
    /// PANELBAR cut at the filled width, flat 0x7A after it (FUN_0013249c).
    void gauge(float fraction, int y, const Frame& frame);
    /// The status lines from (4,3) of the HUD's screen (FUN_0012f953):
    /// 640 x 480 pixels and FONT0010 in the hi-res text; each line in its
    /// queued colour over a 0x7F shadow at +1,+1, the next line the font's
    /// height + 2 lower.
    void draw_status(const HudText& text, const Frame& frame);
    void draw_countdown(const HudState& state, const Frame& frame);
    retroeng::Vec2 aim_at(const HudState& state, const Frame& frame) const;
    void draw_lock(const HudState& state, const Frame& frame);
    void draw_crosshair(const HudState& state, const Frame& frame);
    bool draw_dos_aim(const retroeng::Vec2& c, const Frame& frame);
    void draw_dot(const retroeng::Vec2& c, const Frame& frame);
    void draw_cross(const retroeng::Vec2& c, const Frame& frame);
    /// CROSHAIR.IMG in the jeep and the HK: the low set's art blown up by a
    /// whole number (it is drawn for 200 lines, the 640 x 480 art for 480), or
    /// in the hi-res set and the MODERN HUD the 640 x 480 art as vectors at
    /// the screen's own resolution (ReticleShape).
    bool draw_reticle(const retroeng::Vec2& c, const Frame& frame);
    ReticleShape* shape();
    /// Rects with their edges on whole pixels (a line keeps one width), arcs
    /// as strips one art pixel wide.
    void draw_shape(const ReticleShape& shape, const retroeng::Vec2& c,
                    float s, const Frame& frame);
    void blit(const HudImage* image, const retroeng::render::RectF& target);

    void draw_modern(const HudState& state, const HudText& text,
                     const Frame& frame,
                     const retroeng::render::RectF& avoid);
    /// COMPASS.IMG through DOS's window, framed, a mark over its middle.
    void draw_compass(const HudState& state, const ModernLayout& layout,
                      const Frame& frame, const retroeng::Vec4& edge);
    /// A caption, the value in percent right-aligned, the PANELBAR gauge cut
    /// at the value.
    void gauge_row(std::string_view caption, float fraction,
                   const retroeng::render::RectF& row,
                   const ModernLayout& layout, const Frame& frame);
    /// An icon box: backing, the panel's icon, the count at its bottom right.
    void icon_box(const HudImage* icon, const std::optional<std::string>& count,
                  const retroeng::render::RectF& box,
                  const ModernLayout& layout, const Frame& frame,
                  const retroeng::Vec4& edge);
    /// Text on whole screen pixels over the status lines' shadow.
    void say(retroeng::render::BitmapFont& font, std::string_view text,
             const retroeng::Vec2& at, int pixel, const Frame& frame,
             const retroeng::Vec4& colour,
             retroeng::render::TextAlign align =
                 retroeng::render::TextAlign::left);
    static retroeng::render::RectF canvas(
        const retroeng::render::RectF& r, const Frame& frame);

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    std::optional<retroeng::render::BitmapFont> font_;
    std::optional<retroeng::render::BitmapFont> hi_font_;
    std::unique_ptr<HudArt> art_;
    std::optional<ReticleShape> shape_;
    bool shape_tried_ = false;
    MessageBox messages_;
    StatusQueue status_;
    /// The text draw() captures into (a draw on the simulation's thread).
    HudText text_;
    /// The last draw's style and pixels per millimetre (draw side).
    HudStyle style_ = HudStyle::Classic;
    float px_per_mm_ = 0.0f;
};

}  // namespace skynet::hud
