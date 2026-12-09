#include "ui/hud/modern_layout.h"

#include <algorithm>
#include <cmath>

#include "gameplay/hud/ui_metrics.h"

namespace skynet::hud {
namespace {

bool intersects(const RectF& a, const RectF& b) {
    return a.left() < b.right() && b.left() < a.right() &&
           a.top() < b.bottom() && b.top() < a.bottom();
}

}  // namespace

ModernLayout ModernLayout::for_size(int width, int height, float px_per_mm) {
    ModernLayout layout;
    layout.width = width;
    layout.height = height;
    layout.unit = UiMetrics::text_pixel(
        std::max(1, static_cast<int>(std::round(
                        static_cast<float>(height) / lines_per_unit))),
        row_height, px_per_mm);
    return layout;
}

float ModernLayout::bottom() const {
    return static_cast<float>(height) - px(margin);
}

RectF ModernLayout::row(float y) const {
    return RectF{px(margin), y, px(plate_width),
                 px(row_height)};
}

RectF ModernLayout::thrown() const {
    return RectF{px(margin), bottom() - px(thrown_height),
                 px(thrown_width), px(thrown_height)};
}

RectF ModernLayout::primary() const {
    const RectF box = thrown();
    return RectF{box.right() + px(4), box.y, px(primary_width),
                 px(primary_height)};
}

RectF ModernLayout::health() const {
    return row(thrown().y - px(gap) - px(row_height));
}

RectF ModernLayout::armour() const {
    return row(health().y - px(row_height));
}

RectF ModernLayout::rad() const {
    return RectF{px(margin), armour().y - px(gap) - px(rad_height),
                 px(rad_width), px(rad_height)};
}

RectF ModernLayout::plate() const {
    return RectF{px(margin), rad().y, px(plate_width),
                 bottom() - rad().y};
}

RectF ModernLayout::bar(const RectF& row) const {
    return RectF{row.x + px(bar_left),
                 row.y + px((row_height - bar_height) / 2),
                 px(plate_width - bar_left), px(bar_height)};
}

RectF ModernLayout::compass() const {
    const float w = px(37);
    return RectF{std::floor((static_cast<float>(width) - w) / 2.0f),
                 px(margin), w, px(14)};
}

RectF ModernLayout::messages(const Vec2& content, const RectF& avoid) const {
    const float w = content.x + px(2 * message_pad);
    const float h = content.y + px(2 * message_pad);
    const RectF box{static_cast<float>(width) - px(margin) - w,
                    bottom() - h, w, h};
    if ((avoid.width == 0.0f && avoid.height == 0.0f) ||
        !intersects(box, avoid)) {
        return box;
    }

    // Above the buttons; beside them (to their left) when above would reach
    // the crosshair.
    RectF above = box;
    above.y = avoid.top() - px(margin) - h;
    RectF beside = box;
    beside.x = avoid.left() - px(margin) - w;
    return above.top() >= message_ceiling() ||
                   intersects(beside, plate()) ||
                   beside.left() < px(margin)
               ? above
               : beside;
}

float ModernLayout::message_ceiling() const {
    return std::floor(static_cast<float>(height) / 2.0f) +
           px(2 * margin);
}

int ModernLayout::message_rows(float box_width, float pitch, float trim,
                               const RectF& avoid) const {
    int rows = std::max(
        1, static_cast<int>(static_cast<float>(height) / pitch));
    while (rows > 1 &&
           messages(Vec2{box_width, static_cast<float>(rows) * pitch - trim},
                    avoid)
                   .top() < message_ceiling()) {
        --rows;
    }
    return rows;
}

int ModernLayout::text_pixel(int grid) const {
    return std::max(1, unit / std::max(1, grid));
}

}  // namespace skynet::hud
