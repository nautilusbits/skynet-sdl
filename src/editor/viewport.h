#pragma once

// The Viewport window (Port of SkyNet.Edit/EditorApp.Viewport.cs): the picture
// of the 3D view (a view target the camera is drawn into) and the area the
// pointer is mapped through.

#include <cstdint>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/view_target.h"
#include "editor/view_area.h"

namespace retroeng::render {
struct View;
}

namespace skynet::editor {

class EditorCamera;
class EditorWindow;
struct EditorOptions;

/// The view's picture; rgba empty: none.
struct ViewPicture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

class Viewport {
public:
    static constexpr const char* title = "Viewport";

    Viewport(const EditorOptions& options, EditorWindow& window);

    void make_target();

    /// The Viewport window: the target's picture, the view gizmo turned with
    /// `camera`, and the area the pointer is mapped through; docked first in
    /// node `home`.
    void draw(std::uint32_t home, const EditorCamera& camera);

    /// The camera drawn into the view target at the area's size.
    void render(const retroeng::render::View& camera,
                const retroeng::Vec4& sky);

    /// The target's picture as drawn last, opaque.
    ViewPicture capture();

    /// The view's area; before the Viewport window is first drawn, the whole
    /// window's.
    ViewArea area() const;
    /// The Viewport window's own area, its size 0 before it is first drawn.
    const ViewArea& drawn_area() const { return view_area_; }

    /// The pointer in the view's coordinates.
    retroeng::Vec2 mouse() const;

    /// Whether the keys are the view's.
    bool keys() const;

    /// The Viewport window drawn last frame (visible, not hidden behind a tab).
    bool shown() const { return view_shown_; }
    bool hovered() const { return view_hovered_; }

    /// The view was clicked; the next call is false until it is again.
    bool clicked() const { return view_clicked_; }
    void forget_click() { view_clicked_ = false; }

    /// The right mouse looks when it went down over the view; it goes on until
    /// released.
    bool looking(bool right_down);

    /// A rectangle (view coordinates, `colour` ImGui ABGR) drawn over the
    /// picture by the next draw only: box select's.
    void mark_box(const retroeng::Vec2& min, const retroeng::Vec2& max,
                  std::uint32_t colour) {
        box_ = ViewBox{min, max, colour};
    }

private:
    /// The marked box over the picture.
    void draw_box();

    struct ViewBox {
        retroeng::Vec2 min;
        retroeng::Vec2 max;
        std::uint32_t colour = 0;
    };

    const EditorOptions& options_;
    EditorWindow& window_;
    retroeng::render::ViewTarget view_target_;
    ViewArea view_area_;
    bool view_shown_ = false;
    bool view_hovered_ = false;
    bool view_focused_ = false;
    bool view_clicked_ = false;
    bool looking_ = false;
    std::optional<ViewBox> box_;
};

}  // namespace skynet::editor
