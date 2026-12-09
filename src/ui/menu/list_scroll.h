#pragma once

// Port of SkyNet.Game/Menu/ListScroll.cs: the pointer's ways to scroll a menu
// list, the wheel, the thumb dragged, a click on the track paging and the rows
// dragged. The screen keeps its first row shown; update() moves it.

#include <optional>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "ui/menu/menu_input.h"

namespace skynet::menu {

class ListScroll {
public:
    /// Rows per wheel notch.
    static constexpr int wheel_rows = 2;

    ListScroll(int visible, int row_pitch)
        : visible_(visible), row_pitch_(row_pitch) {}

    /// The thumb's rectangle in `track` for `count` rows from `top`.
    retroeng::render::Rect thumb(const retroeng::render::Rect& track, int top,
                                 int count) const;

    /// The frame's pointer (`at` in DOS pixels, null when it did not move) on
    /// a list of `count` rows: true when it scrolled or holds a drag, so the
    /// screen takes no other input from it. A click on the rows still goes on
    /// to them.
    bool update(const MenuInput& input, const std::optional<retroeng::Vec2>& at,
                int& top, int count, const retroeng::render::Rect& body,
                const retroeng::render::Rect& track);

private:
    enum class Grab { None, Thumb, Rows };

    Grab grab_ = Grab::None;
    /// Thumb: the pointer's offset into it; rows: where the drag began.
    float grab_y_ = 0.0f;
    int grab_top_ = 0;
    /// Wheel notches not yet a row (a touchpad's fractions).
    float wheel_ = 0.0f;
    int visible_ = 0;
    int row_pitch_ = 1;
};

}  // namespace skynet::menu
