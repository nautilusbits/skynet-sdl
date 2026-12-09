#pragma once

// A Place item dragged into the view (Port of SkyNet.Edit/EditorApp.Drop.cs):
// its outline (the ghost) where it would land, put down when the button is let
// go.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/place_palette.h"

namespace retroeng::editor {
class SelectionOutline;
}

namespace skynet::editor {

class EditorSession;
class EditorWindow;
class Selection;
class ShownLevel;
class ViewPicker;
class Viewport;

class PlaceDrag {
public:
    PlaceDrag(EditorSession& session, ShownLevel& shown, Selection& selection,
              ViewPicker& picker, Viewport& viewport, EditorWindow& window);
    ~PlaceDrag();

    /// A drag of the last item drawn begins or goes on: source gives what it
    /// places.
    void source(const std::function<std::optional<PlaceItem>()>& source);
    /// The drag's frame, after every panel: the ghost's point under the pointer
    /// when it is over the view, the drop when the button is let go, Esc
    /// cancelling.
    void frame();
    /// The dragged item's outline where it would land: a model's triangles,
    /// else its pick box.
    void draw();

    /// Before the level's mark: a re-bake releases what is made after it.
    void make();

private:
    /// The armed item's model (its triangles in its own space, and its box).
    struct GhostModel {
        std::string name;
        std::vector<retroeng::Vec3> triangles;
        retroeng::Vec3 min;
        retroeng::Vec3 max;
    };

    /// The item put down at the ghost (nothing when there is none), the drag
    /// over.
    void drop_item(const PlaceItem& item);
    void cancel();

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    ViewPicker& picker_;
    Viewport& viewport_;
    EditorWindow& window_;
    std::optional<PlaceItem> drag_item_;
    /// Esc let go of the drag: none begins again until the button is up.
    bool drag_cancelled_ = false;
    /// place.drag: the pointer held at this pixel (no mouse) until place.drop.
    std::optional<retroeng::Vec2> drag_pixel_;
    std::optional<retroeng::Vec3> ghost_at_;
    std::unique_ptr<retroeng::editor::SelectionOutline> ghost_outline_;
    std::optional<GhostModel> ghost_model_;
    std::vector<retroeng::Vec3> ghost_placed_;
};

}  // namespace skynet::editor
