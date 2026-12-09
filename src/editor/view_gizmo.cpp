#include "editor/view_gizmo.h"

#include <algorithm>
#include <cmath>

#include <imgui.h>

#include "editor/view_area.h"

namespace skynet::editor {

using retroeng::Vec2;
using retroeng::Vec3;

namespace {

constexpr int axis_count = 3;

/// X red, Y green, Z blue (as most 3D tools); the negative ends dimmed.
constexpr ImU32 axis_colours[axis_count] = {
    IM_COL32(230, 70, 70, 255), IM_COL32(110, 200, 80, 255),
    IM_COL32(80, 140, 240, 255)};
constexpr const char* axis_names[axis_count] = {"X", "Y", "Z"};
constexpr int dimmed_alpha = 110;

/// Sizes in font heights: the arm, the end dots, the margin from the corner.
constexpr float arm_fonts = 2.0f;
constexpr float dot_fonts = 0.42f;
constexpr float margin_fonts = 0.8f;
constexpr float line_fonts = 0.12f;

/// A disc behind the axes, so they read over any picture.
constexpr ImU32 backdrop_colour = IM_COL32(20, 20, 24, 120);

Vec3 unit(int axis) {
    Vec3 v;
    if (axis == 0) {
        v.x = 1.0f;
    } else if (axis == 1) {
        v.y = 1.0f;
    } else {
        v.z = 1.0f;
    }
    return v;
}

ImU32 dimmed(ImU32 colour) {
    return (colour & ~IM_COL32_A_MASK) |
           (static_cast<ImU32>(dimmed_alpha) << IM_COL32_A_SHIFT);
}

}  // namespace

std::array<GizmoAxis, 6> ViewGizmo::axes(float yaw, float pitch) {
    // The camera's frame as EditorCamera's: forward from yaw and pitch, right
    // from yaw alone (level, defined even looking straight up or down).
    const Vec3 forward{-std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                       -std::cos(yaw) * std::cos(pitch)};
    const Vec3 right{std::cos(yaw), 0.0f, -std::sin(yaw)};
    const Vec3 up = retroeng::cross(right, forward);

    std::array<GizmoAxis, 6> out;
    for (int axis = 0; axis < axis_count; ++axis) {
        for (AxisEnd end : {AxisEnd::Positive, AxisEnd::Negative}) {
            const float sign = end == AxisEnd::Positive ? 1.0f : -1.0f;
            const Vec3 way = unit(axis) * sign;
            GizmoAxis& a = out[static_cast<std::size_t>(
                axis * 2 + (end == AxisEnd::Positive ? 0 : 1))];
            a.axis = axis;
            a.end = end;
            // Screen y grows downwards.
            a.screen = Vec2{retroeng::dot(way, right), -retroeng::dot(way, up)};
            a.depth = retroeng::dot(way, forward);
        }
    }

    std::stable_sort(out.begin(), out.end(),
                     [](const GizmoAxis& a, const GizmoAxis& b) {
                         return a.depth > b.depth;
                     });
    return out;
}

void ViewGizmo::draw(ImDrawList& list, const ViewArea& area, float yaw,
                     float pitch) {
    const float font = ImGui::GetFontSize();
    const float arm = font * arm_fonts;
    const float dot = font * dot_fonts;
    const float reach = arm + dot;
    const float margin = font * margin_fonts;
    if (area.size.x < 2.0f * (reach + margin) ||
        area.size.y < 2.0f * (reach + margin)) {
        return;
    }

    const ImVec2 centre(area.min.x + margin + reach,
                        area.min.y + area.size.y - margin - reach);
    list.AddCircleFilled(centre, reach + dot * 0.5f, backdrop_colour);

    for (const GizmoAxis& a : axes(yaw, pitch)) {
        const ImVec2 tip(centre.x + a.screen.x * arm,
                         centre.y + a.screen.y * arm);
        const ImU32 colour = axis_colours[a.axis];
        if (a.end == AxisEnd::Negative) {
            list.AddCircleFilled(tip, dot * 0.6f, dimmed(colour));
            continue;
        }

        list.AddLine(centre, tip, colour, std::max(1.0f, font * line_fonts));
        list.AddCircleFilled(tip, dot, colour);
        const char* name = axis_names[a.axis];
        const ImVec2 text = ImGui::CalcTextSize(name);
        list.AddText(ImVec2(tip.x - text.x * 0.5f, tip.y - text.y * 0.5f),
                     IM_COL32(15, 15, 15, 255), name);
    }
}

}  // namespace skynet::editor
