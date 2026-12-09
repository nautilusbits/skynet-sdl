#pragma once

// The view gizmo: the world's axes in the Viewport's bottom-left corner,
// turned with the editor camera so the user sees which way he looks. An
// indicator only (no clicks).
//
//        Y
//        |        each axis a line from the centre; the positive end
//        o---X    coloured and labelled, the negative end a dimmed dot;
//       /         drawn far to near, so the nearer ends overlap the rest
//      Z

#include <array>

#include "retroeng/core/math.h"

struct ImDrawList;

namespace skynet::editor {

struct ViewArea;

/// Which end of an axis.
enum class AxisEnd { Positive, Negative };

/// One axis end as the camera sees it: `axis` 0 X, 1 Y, 2 Z; `screen` its way
/// on the view (unit length when it lies across it; x right, y down);
/// `depth` how far it points away from the eye (-1..1).
struct GizmoAxis {
    int axis = 0;
    AxisEnd end = AxisEnd::Positive;
    retroeng::Vec2 screen;
    float depth = 0.0f;
};

class ViewGizmo {
public:
    /// The six axis ends seen from a camera at `yaw` and `pitch` (radians, as
    /// EditorCamera's), the farthest first.
    static std::array<GizmoAxis, 6> axes(float yaw, float pitch);

    /// Draws the gizmo into `list` in `area`'s bottom-left corner.
    static void draw(ImDrawList& list, const ViewArea& area, float yaw,
                     float pitch);
};

}  // namespace skynet::editor
