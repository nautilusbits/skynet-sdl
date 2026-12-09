#pragma once

// Port of SkyNet.Game/Hud/ModernLayout.cs: where the MODERN HUD's widgets go
// on a width x height frame, in screen pixels. Sized in DOS 320 x 200 pixels
// (the panel art's own) times `unit`, a whole number that grows with the
// height: half the classic panel's scale, so the art stays crisp and the
// widgets small.
//
//                  [compass]                     top centre
//
//                      +                         crosshair: the frame's centre
//
// [RADCOUNT]                          [messages] bottom right, only while typed
// ARMOR  100 ======
// HEALTH 100 ======
// [thrown 3][primary  500]                       bottom left

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"

namespace skynet::hud {

using retroeng::Vec2;
using retroeng::render::RectF;

struct ModernLayout {
    /// Frame lines per unit step: 2 at 800 lines, 4 at 1440.
    static constexpr float lines_per_unit = 400.0f;
    /// The gap to the frame's edges and between widgets (DOS pixels).
    static constexpr int margin = 6;
    static constexpr int gap = 3;
    /// A caption / value / gauge row and its parts (DOS pixels).
    static constexpr int row_height = 8;
    static constexpr int caption_width = 36;
    static constexpr int value_right = 60;
    static constexpr int bar_left = 64;
    static constexpr int bar_height = 5;
    /// The panel's icon boxes (DOS's (3,180) and (50,180)) and RADCOUNT.CFA's
    /// size.
    static constexpr int thrown_width = 39;
    static constexpr int thrown_height = 17;
    static constexpr int primary_width = 83;
    static constexpr int primary_height = 17;
    static constexpr int rad_width = 41;
    static constexpr int rad_height = 10;
    static constexpr int plate_width = 39 + 4 + 83;
    /// The message box's padding (DOS pixels).
    static constexpr int message_pad = 3;

    int width = 0;
    int height = 0;
    int unit = 1;

    /// The layout of a frame; on a screen of `px_per_mm` (UiMetrics::px_per_mm)
    /// a row stays readable.
    static ModernLayout for_size(int width, int height,
                                 float px_per_mm = 0.0f);

    /// The bottom-left icon row: the thrown item's box, then the primary's.
    RectF thrown() const;
    RectF primary() const;

    /// The HEALTH row above the icons, ARMOR (HULL in a vehicle) above it.
    RectF health() const;
    RectF armour() const;

    /// RADCOUNT's SAFE / CAUTION / DANGER over the gauges.
    RectF rad() const;

    /// The whole bottom-left plate (what the deathmatch's chat stays above).
    RectF plate() const;

    /// A gauge row's bar (the row's right part, centred down it).
    RectF bar(const RectF& row) const;

    /// The compass: DOS's 37 x 14 window, top centre.
    RectF compass() const;

    /// The message box for `content` (screen pixels of text) at the bottom
    /// right, padded; above `avoid` (the touch buttons) when it would cover
    /// them, or left of them when above would reach the crosshair.
    RectF messages(const Vec2& content, const RectF& avoid) const;

    /// The highest the message box reaches: below the crosshair (the frame's
    /// middle) and its arms.
    float message_ceiling() const;

    /// The most text lines (`pitch` apart, the last `trim` short) a `width`
    /// wide message box holds under message_ceiling() where messages() puts
    /// it; at least 1. A longer message shows its newest lines, as the panel's
    /// window scrolls.
    int message_rows(float box_width, float pitch, float trim,
                     const RectF& avoid) const;

    /// Screen pixels per font pixel: the unit for FONT0004, half of it (at
    /// least 1) for the hi-res set's FONT0010, which is drawn on a grid twice
    /// as fine.
    int text_pixel(int grid) const;

private:
    float px(int dos) const { return static_cast<float>(dos * unit); }
    float bottom() const;
    RectF row(float y) const;
};

}  // namespace skynet::hud
