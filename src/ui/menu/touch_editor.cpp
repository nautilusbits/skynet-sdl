// Port of SkyNet.Game/Menu/TouchEditor.cs.

#include "ui/menu/touch_editor.h"

#include <algorithm>
#include <array>
#include <utility>

namespace skynet::menu {

namespace {

using hud::TouchLayout;
using hud::TouchSpot;
using retroeng::Vec2;
using retroeng::render::RectF;

/// A finger moves a control only past this many button sides (a tap's
/// wobble selects).
constexpr float drag_start = 0.3f;

/// Areas this close (button sides) touch, not overlap: a place's rounding.
constexpr float touching = 0.01f;

/// SMALLER / BIGGER step, in buttons.
constexpr float size_step = 0.1f;

/// A tool's height in buttons, its width in heights, the gap in heights.
constexpr float tool_height = 0.55f;
constexpr float tool_width = 2.4f;
constexpr float tool_gap = 0.25f;

/// RESET stands apart from the rest by this many gaps.
constexpr float reset_gaps = 3.0f;

/// The row takes at most this part of the screen's width.
constexpr float row_part = 0.95f;

constexpr std::array<TouchEditor::Tool, 5> tool_order{
    TouchEditor::Tool::Reset, TouchEditor::Tool::Smaller,
    TouchEditor::Tool::Bigger, TouchEditor::Tool::Cancel,
    TouchEditor::Tool::Save};

const std::string stick_id(TouchLayout::stick_id);
const std::string pause_id(TouchLayout::pause_id);

/// System.Drawing's RectangleF.Inflate: grown by `by` on every side.
RectF inflate(const RectF& r, float by) {
    return RectF{r.x - by, r.y - by, r.width + 2.0f * by,
                 r.height + 2.0f * by};
}

/// System.Drawing's RectangleF.IntersectsWith.
bool intersects(const RectF& a, const RectF& b) {
    return b.x < a.right() && a.x < b.right() && b.y < a.bottom() &&
           a.y < b.bottom();
}

}  // namespace

TouchEditor::TouchEditor(std::map<std::string, std::string> saved,
                         std::vector<Button> buttons)
    : saved_(std::move(saved)),
      buttons_(std::move(buttons)),
      layout_(saved_) {}

std::vector<std::string> TouchEditor::ids() const {
    std::vector<std::string> out;
    out.reserve(buttons_.size() + 2);
    for (const Button& b : buttons_) {
        out.push_back(b.label);
    }
    out.push_back(pause_id);
    out.push_back(stick_id);
    return out;
}

bool TouchEditor::changed() const { return layout_.save() != saved_; }

void TouchEditor::measure(const hud::TouchRoom& room) {
    if (room == room_) {
        return;
    }

    room_ = room;
    lay_tools();
}

RectF TouchEditor::area_of(const std::string& id) const {
    return area(id, spot_of(id));
}

RectF TouchEditor::area(const std::string& id, const TouchSpot& spot) const {
    const Vec2 centre = TouchLayout::centre(spot, room_.screen, room_.side);
    const float half = TouchLayout::reach(id, spot.size) * room_.side;
    return RectF{centre.x - half, centre.y - half, 2.0f * half, 2.0f * half};
}

TouchEditor::Outcome TouchEditor::press(const Vec2& at) {
    for (const ToolArea& t : tools_) {
        if (t.area.contains(at.x, at.y)) {
            return use(t.tool);
        }
    }

    for (const std::string& id : ids()) {
        if (!area_of(id).contains(at.x, at.y)) {
            continue;
        }

        selected_ = id;
        grip_ = Grip::Down;
        down_ = at;
        grab_ = TouchLayout::centre(spot_of(id), room_.screen, room_.side) - at;
        return Outcome::Editing;
    }

    return Outcome::Editing;
}

void TouchEditor::drag(const Vec2& at) {
    if (grip_ == Grip::None || !selected_) {
        return;
    }

    if (grip_ == Grip::Down && distance(at, down_) < drag_start * room_.side) {
        return;
    }

    // The row moves to the other edge from the control.
    const std::string part = *selected_;
    grip_ = Grip::Moving;
    place(part, at + grab_, spot_of(part).size);
    const Vec2 centre =
        TouchLayout::centre(spot_of(part), room_.screen, room_.side);
    const Edge edge =
        centre.y < room_.screen.y / 2.0f ? Edge::Bottom : Edge::Top;
    if (edge != edge_) {
        edge_ = edge;
        lay_tools();
    }
}

void TouchEditor::select(int step) {
    const std::vector<std::string> all = ids();
    const int count = static_cast<int>(all.size());
    int index = step > 0 ? 0 : count - 1;
    if (selected_) {
        const auto at = std::find(all.begin(), all.end(), *selected_);
        index = static_cast<int>(at - all.begin()) + step;
        if (at == all.end()) {
            // C#'s IndexOf: -1 for a control no longer there.
            index = -1 + step;
        }
    }
    selected_ = all[static_cast<std::size_t>((index % count + count) % count)];
}

TouchEditor::Outcome TouchEditor::use(Tool tool) {
    switch (tool) {
        case Tool::Reset:
            reset();
            break;
        case Tool::Smaller:
            grow(-1);
            break;
        case Tool::Bigger:
            grow(1);
            break;
        case Tool::Cancel:
            return Outcome::Cancelled;
        case Tool::Save:
            return Outcome::Saved;
    }

    return Outcome::Editing;
}

std::string TouchEditor::caption(Tool tool) {
    switch (tool) {
        case Tool::Reset:
            return "RESET";
        case Tool::Smaller:
            return "SMALLER";
        case Tool::Bigger:
            return "BIGGER";
        case Tool::Cancel:
            return "CANCEL";
        case Tool::Save:
            break;
    }
    return "SAVE";
}

// The selected control's default; when it has it already (or none is
// selected), every default.
void TouchEditor::reset() {
    if (selected_ && layout_.reset(*selected_)) {
        return;
    }

    layout_.reset();
}

void TouchEditor::grow(int step) {
    if (!selected_) {
        return;
    }

    const std::string part = *selected_;
    const TouchSpot spot = spot_of(part);
    const float size = spot.size + static_cast<float>(step) * size_step;
    if (part == stick_id && !layout_.stick()) {
        layout_.resize(part, size);
        return;
    }

    place(part, TouchLayout::centre(spot, room_.screen, room_.side), size);
}

void TouchEditor::place(const std::string& id, const Vec2& centre,
                        float size) {
    if (room_.side <= 0.0f) {
        return;
    }

    TouchSpot spot = TouchLayout::spot_at(id, centre, size, room_);
    if (id != pause_id) {
        spot = TouchLayout::spot_at(id, off_pause(id, spot), spot.size, room_);
    }

    if (on_pause(id, spot)) {
        return;
    }

    layout_.set(id, spot);
}

// A spot's centre pushed out of the pause button by the shortest way that
// stays in the room; unmoved when none does (the move is then refused).
Vec2 TouchEditor::off_pause(const std::string& id,
                            const TouchSpot& spot) const {
    const Vec2 at = TouchLayout::centre(spot, room_.screen, room_.side);
    const float half = TouchLayout::reach(id, spot.size) * room_.side;
    const RectF keep = inflate(area_of(pause_id), half);
    if (!keep.contains(at.x, at.y)) {
        return at;
    }

    const float floor = std::min(room_.floor, room_.screen.y) - half;
    const std::array<Vec2, 4> ways{Vec2{keep.left(), at.y},
                                   Vec2{keep.right(), at.y},
                                   Vec2{at.x, keep.top()},
                                   Vec2{at.x, keep.bottom()}};
    std::optional<Vec2> best;
    for (const Vec2& w : ways) {
        const bool fits = w.x >= half && w.x <= room_.screen.x - half &&
                          w.y >= half && w.y <= floor;
        if (!fits) {
            continue;
        }
        if (!best || distance_squared(w, at) < distance_squared(*best, at)) {
            best = w;
        }
    }
    return best.value_or(at);
}

// A control at a spot and the pause button overlap (more than `touching` of
// a side).
bool TouchEditor::on_pause(const std::string& id,
                           const TouchSpot& spot) const {
    const RectF shrunk = inflate(area(id, spot), -touching * room_.side);
    if (id != pause_id) {
        return intersects(shrunk, area_of(pause_id));
    }

    for (const std::string& other : ids()) {
        if (other != id && intersects(shrunk, area_of(other))) {
            return true;
        }
    }
    return false;
}

// A control's spot; a placed one kept in the room (a hand-edited file may
// put it off).
TouchSpot TouchEditor::spot_of(const std::string& id) const {
    const TouchSpot fallback = id == stick_id   ? TouchLayout::stick_default()
                               : id == pause_id ? TouchLayout::pause_default()
                                                : grid(id);
    const TouchSpot spot = layout_.spot_of(id, fallback);
    if (spot == fallback || room_.side <= 0.0f) {
        return spot;
    }

    return TouchLayout::spot_at(
        id, TouchLayout::centre(spot, room_.screen, room_.side), spot.size,
        room_);
}

TouchSpot TouchEditor::grid(const std::string& id) const {
    for (const Button& b : buttons_) {
        if (b.label == id) {
            return TouchLayout::grid(b.column, b.row);
        }
    }
    return TouchLayout::grid(0, 0);
}

// The tools centred in a row at the top or bottom, smaller when they don't
// fit.
void TouchEditor::lay_tools() {
    tools_.clear();
    float height = tool_height * room_.side;
    float width = tool_width * height;
    float gap = tool_gap * height;
    const float n = static_cast<float>(tool_order.size());
    float total = n * width + (n - 2.0f + reset_gaps) * gap;
    const float fit =
        total > 0.0f ? std::min(1.0f, row_part * room_.screen.x / total) : 1.0f;
    height *= fit;
    width *= fit;
    gap *= fit;
    total *= fit;

    float x = (room_.screen.x - total) / 2.0f;
    const float y = edge_ == Edge::Top ? gap : room_.screen.y - gap - height;
    for (Tool tool : tool_order) {
        tools_.push_back(ToolArea{tool, RectF{x, y, width, height}});
        x += width + (tool == Tool::Reset ? reset_gaps : 1.0f) * gap;
    }
}

}  // namespace skynet::menu
