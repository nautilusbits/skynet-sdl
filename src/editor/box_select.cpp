#include "editor/box_select.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "editor/editor_camera.h"
#include "editor/entity_picking.h"
#include "editor/level_terrain.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/transform_tool.h"
#include "editor/view_click.h"
#include "editor/viewport.h"
#include "render/level.h"

namespace skynet::editor {

namespace {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;

/// The rectangle's colours (ImGui ABGR): blue adds, red takes out.
constexpr std::uint32_t add_colour = 0xFFFF9A3Cu;
constexpr std::uint32_t remove_colour = 0xFF3C3CFFu;

}  // namespace

BoxRect BoxRect::of(const Vec2& a, const Vec2& b) {
    return BoxRect{Vec2{std::min(a.x, b.x), std::min(a.y, b.y)},
                   Vec2{std::max(a.x, b.x), std::max(a.y, b.y)}};
}

bool BoxRect::contains(const Vec2& point) const {
    return point.x >= min.x && point.y >= min.y && point.x <= max.x &&
           point.y <= max.y;
}

namespace box_select {

std::optional<Vec2> project(const ViewArea& area, const Mat4& view,
                            float field_of_view, const Vec3& world) {
    // The camera looks down -z (PickRay::from_view inverted): in front past
    // the near plane, then the perspective divide to NDC, then the view.
    const Vec3 eye = view.transform_point(world);
    const float depth = -eye.z;
    if (depth < EditorCamera::near_plane) {
        return std::nullopt;
    }

    const float tan = std::tan(field_of_view * 0.5f);
    const float ndc_x = eye.x / (depth * tan * area.aspect());
    const float ndc_y = eye.y / (depth * tan);
    return Vec2{(ndc_x + 1.0f) * 0.5f * area.size.x,
                (1.0f - ndc_y) * 0.5f * area.size.y};
}

std::vector<int> hits(const std::vector<retroeng::editor::PickTarget>& targets,
                      const std::set<int>& skip, const BoxRect& rect,
                      const ViewArea& area, const Mat4& view,
                      float field_of_view, float far) {
    std::vector<int> keys;
    for (const retroeng::editor::PickTarget& target : targets) {
        if (skip.count(target.key) != 0) {
            continue;
        }

        // Past the draw distance it is not drawn: not selected either.
        const Vec3 centre = (target.min + target.max) * 0.5f;
        if (view.transform_point(centre).length() > far) {
            continue;
        }
        const std::optional<Vec2> at =
            project(area, view, field_of_view, centre);
        if (at && rect.contains(*at)) {
            keys.push_back(target.key);
        }
    }
    return keys;
}

std::vector<int> merge(const std::vector<int>& selected,
                       const std::vector<int>& hits, BoxMode mode) {
    const auto held = [](const std::vector<int>& list, int key) {
        return std::find(list.begin(), list.end(), key) != list.end();
    };

    if (mode == BoxMode::Replace) {
        return hits;
    }

    std::vector<int> out;
    for (const int key : selected) {
        if (mode == BoxMode::Remove && held(hits, key)) {
            continue;
        }
        out.push_back(key);
    }
    if (mode == BoxMode::Remove) {
        return out;
    }

    for (const int key : hits) {
        if (!held(out, key)) {
            out.push_back(key);
        }
    }
    return out;
}

}  // namespace box_select

BoxSelect::BoxSelect(ShownLevel& shown, Selection& selection,
                     EditorCamera& camera, Viewport& viewport, ViewClick& click,
                     TransformTool& transform, LevelTerrain& terrain)
    : shown_(shown),
      selection_(selection),
      camera_(camera),
      viewport_(viewport),
      click_(click),
      transform_(transform),
      terrain_(terrain) {}

ClickUse BoxSelect::input() {
    // ImGui's state of the frame just built: a press seen once, as the view's
    // click is.
    const ImGuiIO& io = ImGui::GetIO();
    const Vec2 mouse = viewport_.mouse();
    if (!from_) {
        if (io.MouseClicked[ImGuiMouseButton_Left] && viewport_.hovered() &&
            !transform_.dragging() && !click_.armed && !click_.link_from &&
            shown_.picking() != nullptr &&
            (io.KeyShift || io.KeyCtrl || empty_at(mouse))) {
            from_ = mouse;
        }
        return ClickUse::Pick;
    }

    const BoxRect rect = BoxRect::of(*from_, mouse);
    const bool dragged = rect.max.x - rect.min.x >= drag_min ||
                         rect.max.y - rect.min.y >= drag_min;
    const BoxMode mode = io.KeyCtrl    ? BoxMode::Remove
                         : io.KeyShift ? BoxMode::Add
                                       : BoxMode::Replace;
    if (io.MouseDown[ImGuiMouseButton_Left]) {
        if (dragged) {
            viewport_.mark_box(rect.min, rect.max,
                               mode == BoxMode::Remove ? remove_colour
                                                       : add_colour);
        }
        return ClickUse::Pick;
    }

    // Let go: a short drag stays a click.
    from_.reset();
    if (!dragged) {
        return ClickUse::Pick;
    }
    finish(rect, mode);
    return ClickUse::Taken;
}

bool BoxSelect::empty_at(const Vec2& point) const {
    // A plain drag boxes only from empty space: on an entity it is that
    // entity's click.
    const ViewArea area = viewport_.area();
    const retroeng::editor::PickRay ray = camera_.ray(area, point);
    return !shown_.picking()->pick(
        ray,
        shown_.level() != nullptr && shown_.level()->outdoor()
            ? terrain_.ground_field()
            : nullptr,
        shown_.unpickable());
}

void BoxSelect::finish(const BoxRect& rect, BoxMode mode) {
    if (shown_.picking() == nullptr || !shown_.instance()) {
        return;
    }

    const std::vector<int> hits = box_select::hits(
        shown_.picking()->targets(), shown_.unpickable(), rect,
        viewport_.area(), camera_.view(), camera_.field_of_view(),
        shown_.level() != nullptr ? shown_.level()->far()
                                  : EditorCamera::far_plane);
    std::string layer;
    const std::vector<int> keys =
        box_select::merge(selection_.keys(layer), hits, mode);
    if (keys.empty()) {
        selection_.clear();
    } else {
        selection_.select_keys(keys);
    }

    retroeng::Log::info(
        "Edit", std::string("Box select: ") + std::to_string(hits.size()) +
                    (mode == BoxMode::Remove ? " out, " : " in, ") +
                    std::to_string(keys.size()) + " selected");
}

}  // namespace skynet::editor
