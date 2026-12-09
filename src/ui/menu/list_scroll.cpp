// Port of SkyNet.Game/Menu/ListScroll.cs.

#include "ui/menu/list_scroll.h"

#include <algorithm>
#include <cmath>

namespace skynet::menu {

using retroeng::Vec2;
using retroeng::render::Rect;

namespace {

bool inside(const Rect& r, const Vec2& p) {
    return p.x >= static_cast<float>(r.left()) &&
           p.x < static_cast<float>(r.right()) &&
           p.y >= static_cast<float>(r.top()) &&
           p.y < static_cast<float>(r.bottom());
}

}  // namespace

Rect ListScroll::thumb(const Rect& track, int top, int count) const {
    const int rows = std::max(1, count);
    const int height = std::max(4, track.height * visible_ / rows);
    const int y = track.y + (track.height - height) * top /
                                std::max(1, count - visible_);
    return Rect{track.x, y, track.width, height};
}

bool ListScroll::update(const MenuInput& input,
                        const std::optional<Vec2>& at, int& top, int count,
                        const Rect& body, const Rect& track) {
    const int max_top = std::max(0, count - visible_);
    if (!input.held) {
        grab_ = Grab::None;
    }

    if (max_top == 0) {
        return false;
    }

    // The wheel: up scrolls up.
    if (input.wheel != 0.0f && grab_ == Grab::None) {
        wheel_ += input.wheel;
        const int notches = static_cast<int>(wheel_);
        wheel_ -= static_cast<float>(notches);
        top = std::clamp(top - notches * wheel_rows, 0, max_top);
        return true;
    }

    if (!at.has_value()) {
        return grab_ != Grab::None;
    }
    const Vec2 p = *at;

    switch (grab_) {
        case Grab::Thumb: {
            const Rect thumb_rect = thumb(track, top, count);
            const int room = std::max(1, track.height - thumb_rect.height);
            top = std::clamp(
                static_cast<int>(std::lround(
                    (p.y - grab_y_ - static_cast<float>(track.y)) *
                    static_cast<float>(max_top) / static_cast<float>(room))),
                0, max_top);
            return true;
        }
        case Grab::Rows:
            // Rows follow the finger: dragged up, later rows come into view.
            top = std::clamp(
                grab_top_ + static_cast<int>(std::lround(
                                (grab_y_ - p.y) /
                                static_cast<float>(row_pitch_))),
                0, max_top);
            return true;
        case Grab::None:
            break;
    }

    if (!input.click) {
        return false;
    }

    if (inside(track, p)) {
        const Rect thumb_rect = thumb(track, top, count);
        if (p.y >= static_cast<float>(thumb_rect.top()) &&
            p.y < static_cast<float>(thumb_rect.bottom())) {
            grab_ = Grab::Thumb;
            grab_y_ = p.y - static_cast<float>(thumb_rect.y);
            return true;
        }

        top = std::clamp(
            top + (p.y < static_cast<float>(thumb_rect.top()) ? -1 : 1) *
                      (visible_ - 1),
            0, max_top);
        return true;
    }

    if (inside(body, p)) {
        grab_ = Grab::Rows;
        grab_y_ = p.y;
        grab_top_ = top;
    }

    return false;
}

}  // namespace skynet::menu
