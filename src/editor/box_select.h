#pragma once

// Box select, as the Trigger graph's: a left drag in the view draws a
// rectangle; the entities whose pick target's centre (a marker's place, a
// mesh's middle) falls in it become the selection, Shift adds them, Ctrl takes
// them out.
//
//   press   over the view, no gizmo drag, nothing armed or picking; a plain
//           drag only from empty space (on an entity it stays its click)
//   drag    past drag_min points: the rectangle drawn (Viewport::mark_box)
//   release box_select::hits() merged into the selection; the click that
//           ends the drag picks nothing
//
// The selection has no undo history; the box changes only the selection.

#include <optional>
#include <set>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "editor/view_area.h"

namespace skynet::editor {

class EditorCamera;
class LevelTerrain;
class Selection;
class ShownLevel;
class TransformTool;
class Viewport;
struct ViewClick;

/// What the box does with the selection: replaces it (a plain drag), adds
/// to it (Shift) or takes from it (Ctrl), as the Trigger graph's box does.
enum class BoxMode { Replace, Add, Remove };

/// Whether the view's click is still a pick, or the box's release took it.
enum class ClickUse { Pick, Taken };

/// A rectangle of the view (its own coordinates), min top-left.
struct BoxRect {
    retroeng::Vec2 min;
    retroeng::Vec2 max;

    /// The rectangle between two corners in any order.
    static BoxRect of(const retroeng::Vec2& a, const retroeng::Vec2& b);
    bool contains(const retroeng::Vec2& point) const;
};

namespace box_select {

/// Where `world` shows in the view (its coordinates); none behind the camera.
std::optional<retroeng::Vec2> project(const ViewArea& area,
                                      const retroeng::Mat4& view,
                                      float field_of_view,
                                      const retroeng::Vec3& world);

/// The keys of `targets` whose box centre shows inside `rect` within `far`
/// of the camera (the draw distance), `skip` (hidden and locked) left out; in
/// target order.
std::vector<int> hits(const std::vector<retroeng::editor::PickTarget>& targets,
                      const std::set<int>& skip, const BoxRect& rect,
                      const ViewArea& area, const retroeng::Mat4& view,
                      float field_of_view, float far);

/// `selected` (primary first) with `hits` added after it or taken out.
std::vector<int> merge(const std::vector<int>& selected,
                       const std::vector<int>& hits, BoxMode mode);

}  // namespace box_select

class BoxSelect {
public:
    /// A drag shorter than this (points) is a click, not a box.
    static constexpr float drag_min = 4.0f;

    BoxSelect(ShownLevel& shown, Selection& selection, EditorCamera& camera,
              Viewport& viewport, ViewClick& click, TransformTool& transform,
              LevelTerrain& terrain);

    /// After the gizmo's input, before the view's click: starts, follows and
    /// ends a box; Taken when its release ends a box (no pick then).
    ClickUse input();

private:
    /// The box let go: what it holds selected (or deselected).
    void finish(const BoxRect& rect, BoxMode mode);
    /// No entity under view point `point` (the ground or the sky).
    bool empty_at(const retroeng::Vec2& point) const;

    ShownLevel& shown_;
    Selection& selection_;
    EditorCamera& camera_;
    Viewport& viewport_;
    ViewClick& click_;
    TransformTool& transform_;
    LevelTerrain& terrain_;
    /// Where the drag began (view coordinates); none: no box.
    std::optional<retroeng::Vec2> from_;
};

}  // namespace skynet::editor
