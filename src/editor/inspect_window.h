#pragma once

// Play > Preview's Inspect overlay, the drawing: the Inspect window (the
// model's toggles as checkboxes) and, during a preview, the model's lines and
// labels over the view (ImGui's background list, projected with the preview's
// camera). It reads only the model.
//
//   F8 in a preview: the window up and the cursor free to click it; F8 again
//   gives the mouse back to the look.

#include <array>
#include <optional>
#include <utility>

#include "retroeng/core/math.h"

namespace skynet::editor {

class InspectModel;

/// Where the window is drawn: over the editor, over a running preview, or
/// over a preview whose console has the cursor (clickable).
enum class InspectMode {
    Editing,
    Preview,
    Console,
};

class InspectWindow {
public:
    explicit InspectWindow(InspectModel& model);

    /// The window, when the model has it shown.
    void draw(InspectMode mode);
    /// F8 (a preview's): the window up and clickable, or the look back.
    void keys();
    /// The info lines (under the preview's line at `top` pixels) and the
    /// labels, projected by `view_projection`.
    void draw_overlay(const retroeng::Mat4& view_projection, float top);

    /// A world point on a `size` screen at `origin`; none behind the camera.
    static std::optional<retroeng::Vec2> project(
        const retroeng::Vec3& at, const retroeng::Mat4& view_projection,
        const retroeng::Vec2& origin, const retroeng::Vec2& size);
    /// A world line on the screen, cut where it passes behind the camera;
    /// none when all of it is behind.
    static std::optional<std::pair<retroeng::Vec2, retroeng::Vec2>> segment(
        const retroeng::Vec3& a, const retroeng::Vec3& b,
        const retroeng::Mat4& view_projection, const retroeng::Vec2& origin,
        const retroeng::Vec2& size);
    /// A chain line's arrowhead on the screen: its tip at `to`, pointing
    /// away from `from`; none when the line is shorter than the head.
    static std::optional<std::array<retroeng::Vec2, 3>> arrowhead(
        const retroeng::Vec2& from, const retroeng::Vec2& to);

private:
    void draw_info(float top);
    void draw_links(const retroeng::Mat4& view_projection);
    void draw_labels(const retroeng::Mat4& view_projection);

    InspectModel& model_;
};

}  // namespace skynet::editor
