#pragma once

// Port of SkyNet.Edit/ViewArea.cs: the 3D view's place, the Viewport window's
// picture in ImGui's coordinates (points; the desktop's once panels have
// windows of their own) and its pixels per point. Picks, the gizmo, drops, the
// brush and pastes take a point of the view in its own coordinates, origin at
// its top-left.
//
//   ImGui point --(- min)--> view point (0..size) --ndc--> PickRay through the
//   camera at aspect
//   view (points) --(x scale)--> the view target's pixels

#include <algorithm>
#include <cmath>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "retroeng/platform/display.h"

namespace skynet::editor {

struct ViewArea {
    retroeng::Vec2 min;
    retroeng::Vec2 size;
    float scale = 1.0f;

    float aspect() const {
        return size.x / std::max(size.y, 1.0f);
    }

    /// The view target's size: the area in pixels, at least one.
    retroeng::platform::Resolution pixels() const {
        return retroeng::platform::Resolution{
            std::max(1, static_cast<int>(std::lround(size.x * scale))),
            std::max(1, static_cast<int>(std::lround(size.y * scale)))};
    }

    /// An ImGui point in the view's coordinates.
    retroeng::Vec2 local(const retroeng::Vec2& point) const {
        return retroeng::Vec2(point.x - min.x, point.y - min.y);
    }

    bool contains(const retroeng::Vec2& point) const {
        return point.x >= min.x && point.y >= min.y &&
               point.x < min.x + size.x && point.y < min.y + size.y;
    }

    /// The ray through a view point (local()) of a camera looking by `view`.
    retroeng::editor::PickRay ray(const retroeng::Mat4& view,
                                  float field_of_view,
                                  const retroeng::Vec2& point) const {
        return retroeng::editor::PickRay::from_view(
            view, field_of_view, aspect(),
            retroeng::editor::PickRay::ndc(point.x, point.y, size.x, size.y));
    }
};

}  // namespace skynet::editor
