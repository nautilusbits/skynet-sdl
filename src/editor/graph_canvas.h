#pragma once

// Port of SkyNet.Edit/GraphCanvas.cs: the node canvas's behaviour, without
// ImGui (the window draws it; tests drive it with CanvasInput).
//
//   press on:  out pin ─► Linking ──release on an in pin──► Connect
//              in pin with a link ─► Linking (that link's end)
//                          ──release elsewhere──► Disconnect (on a pin: Relink)
//              node ─► Moving ──release──► Move(selection, delta)
//              link ─► link selected (Alt: Disconnect)
//              empty ─► Boxing ──release──► selection = nodes in the box

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/graph_camera.h"
#include "editor/graph_view.h"

namespace skynet::editor {

/// Modifier and command keys the canvas reads in a frame (the window maps
/// keyboard keys to them).
enum class CanvasKeys : unsigned {
    None = 0,
    Shift = 1,
    Ctrl = 2,
    Alt = 4,
    Delete = 8,
    /// F: frames the selection.
    Frame = 16,
    /// Home: fits every node.
    FitAll = 32,
};

inline CanvasKeys operator|(CanvasKeys a, CanvasKeys b) {
    return static_cast<CanvasKeys>(static_cast<unsigned>(a) |
                                   static_cast<unsigned>(b));
}
inline CanvasKeys operator&(CanvasKeys a, CanvasKeys b) {
    return static_cast<CanvasKeys>(static_cast<unsigned>(a) &
                                   static_cast<unsigned>(b));
}
inline bool has(CanvasKeys keys, CanvasKeys key) {
    return (keys & key) != CanvasKeys::None;
}

/// One frame's pointer and keys, screen pixels. `hovered`: the pointer is over
/// the canvas and not over one of its widgets (a press elsewhere starts
/// nothing).
struct CanvasInput {
    retroeng::Vec2 mouse;
    bool hovered = true;
    bool left_pressed = false;
    bool left_down = false;
    bool left_released = false;
    bool left_double = false;
    bool right_pressed = false;
    bool right_down = false;
    bool right_released = false;
    bool middle_pressed = false;
    bool middle_down = false;
    float wheel = 0.0f;
    CanvasKeys keys = CanvasKeys::None;
};

/// Which nodes show all their parameter rows: the selected ones (the rest show
/// the first, so the automatic layout's rows do not overlap), or all.
enum class NodeDetail { Selected, All };

/// What the window does after a frame: nothing, open the add-node menu at a
/// graph point, or activate a node.
enum class CanvasRequestKind { None, AddMenu, Activate };

struct CanvasRequest {
    CanvasRequestKind kind = CanvasRequestKind::None;
    retroeng::Vec2 at;
    int node = 0;
};

/// What Frame fits: the selection (all when none) or every node.
enum class FrameScope { Selection, All };

/// The node canvas's behaviour: pan (middle or right drag), zoom (wheel, around
/// the pointer), select (click, Shift adds, Ctrl toggles, box drag), move the
/// selection, link pins by dragging from one to another, drag a link's input
/// end off to remove it, Delete, F frames the selection, Home fits all. Each
/// finished gesture is one GraphView call.
class GraphCanvas {
public:
    // A press moves this many pixels before it counts as a drag (a right click
    // under it opens the menu).
    static constexpr float drag_pixels = 4.0f;
    static constexpr float wheel_step = 1.15f;

    // A node not shown in full keeps this many parameter rows (its "does"
    // line).
    static constexpr int compact_rows = 1;

    // Focus zooms in at least this far, so the node reads.
    static constexpr float focus_zoom = 0.8f;

    explicit GraphCanvas(std::function<void(const std::string&)> log = {});

    GraphCamera camera;

    NodeDetail detail = NodeDetail::Selected;

    /// The nodes as drawn and hit: the view's, those not in full cut to their
    /// first rows (see refresh).
    const std::vector<CanvasNode>& nodes() const { return shown_; }

    /// Takes the view's nodes as they are now (before drawing).
    void refresh(GraphView& view);

    /// The selected nodes.
    const std::set<int>& selection() const { return selection_; }

    /// The selected link (Delete removes it), if any.
    const std::optional<CanvasLink>& selected_link() const { return selected_link_; }

    /// While moving: how far the selection is dragged (graph units, not yet
    /// sent to the view).
    retroeng::Vec2 move_delta() const { return move_delta_; }

    /// While linking: the pin dragged from (the link drawn from it to the
    /// pointer).
    std::optional<CanvasPin> link_source() const {
        return mode_ == Mode::Linking ? std::optional<CanvasPin>(link_from_)
                                      : std::nullopt;
    }

    /// While linking from an existing link's end: that link (drawn as the
    /// dragged one, not in place).
    std::optional<CanvasLink> detached() const {
        return mode_ == Mode::Linking ? detached_ : std::nullopt;
    }

    /// While box selecting: the box, screen pixels.
    std::optional<std::pair<retroeng::Vec2, retroeng::Vec2>> box() const {
        return mode_ == Mode::Boxing
                   ? std::optional<std::pair<retroeng::Vec2, retroeng::Vec2>>(
                         std::make_pair(press_screen_, last_mouse_))
                   : std::nullopt;
    }

    /// The pointer, graph units (last frame).
    retroeng::Vec2 pointer() const { return camera.to_graph(last_mouse_); }

    /// Where node `id` is drawn: shifted by the drag while it is being moved.
    retroeng::Vec2 shift(int id) const {
        return mode_ == Mode::Moving && selection_.count(id) != 0 ? move_delta_
                                                                  : retroeng::Vec2{};
    }

    /// Selects node `id` alone and pans (and zooms, when far out) to it (a
    /// selection made in the level view).
    void focus(GraphView& view, int id);

    /// Selects exactly `ids` and frames them.
    void show(GraphView& view, const std::vector<int>& ids);

    /// Fits every node (Home) or the selection (F; everything when nothing is
    /// selected).
    void frame(GraphView& view, FrameScope scope);

    /// Runs one frame of input over the canvas at `origin`, `size` pixels.
    CanvasRequest update(GraphView& view, const CanvasInput& input,
                         const retroeng::Vec2& origin,
                         const retroeng::Vec2& size);

    /// Selects node `id` alone (a node just added).
    void select(int id);

private:
    enum class Mode { Idle, Moving, Linking, Boxing };

    // Middle or right drag pans; a right click that did not move asks for the
    // add-node menu.
    CanvasRequest pan(const CanvasInput& input);
    void press(GraphView& view, const CanvasInput& input);
    /// Ctrl toggles the node; Shift adds it; a plain press on an unselected
    /// node selects it alone. Then the selection moves.
    void press_node(int id, CanvasKeys keys);
    /// A link selected; Alt+click cuts it at once (Unreal's convention).
    void press_link(GraphView& view, const CanvasLink& link, CanvasKeys keys);
    void release(GraphView& view, const CanvasInput& input);
    void end_move(GraphView& view);
    /// Released on a pin of the other side: link to it. A dragged-off link end
    /// is removed unless dropped where it was.
    void end_link(GraphView& view, const retroeng::Vec2& mouse);
    /// A box selects the nodes it meets (Shift adds them); a click on empty
    /// canvas clears the selection.
    void end_box(GraphView& view, const CanvasInput& input);
    void keys(GraphView& view, CanvasKeys keys);
    void delete_selected(GraphView& view);
    /// Drops what the view no longer has (an undo took a node or link away).
    void prune(GraphView& view);

    // Selected ids in the view's node order (calls are deterministic, whatever
    // the set's order).
    std::vector<int> ordered(GraphView& view) const;

    static std::optional<CanvasLink> last_into(GraphView& view,
                                               const CanvasPin& pin);

    bool dragged(const retroeng::Vec2& mouse) const {
        return retroeng::distance(mouse, press_screen_) >= drag_pixels;
    }

    void log(const std::string& line) const {
        if (log_) {
            log_(line);
        }
    }

    std::function<void(const std::string&)> log_;
    std::set<int> selection_;
    Mode mode_ = Mode::Idle;
    retroeng::Vec2 press_screen_;
    retroeng::Vec2 press_graph_;
    retroeng::Vec2 last_mouse_;
    bool panning_ = false;
    bool pan_moved_ = false;
    CanvasPin link_from_;
    std::optional<CanvasLink> detached_;
    bool fitted_ = false;
    std::vector<CanvasNode> shown_;
    std::optional<int> pending_focus_;
    std::optional<CanvasLink> selected_link_;
    retroeng::Vec2 move_delta_;
};

}  // namespace skynet::editor
