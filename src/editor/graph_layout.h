#pragma once

// Port of SkyNet.Edit/GraphLayout.cs: where a node's parts are, in graph
// units, and what lies under a point.
//
//   position ┌──────────────────────┐
//            │ title (kind colour)  │ header
//          ● │ in            next   │ ●   pin rows: max(inputs, outputs)
//            │ act    [slide Y +64] │     parameter rows
//            └──────────────────────┘
//            ◄──────── width ───────►

#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/graph_view.h"

namespace skynet::editor {

/// A link's cubic Bezier: from an output pin rightwards, into an input pin
/// from the left.
struct GraphCurve {
    retroeng::Vec2 a;
    retroeng::Vec2 b;
    retroeng::Vec2 c;
    retroeng::Vec2 d;
};

class GraphLayout {
public:
    static constexpr float width = 230.0f;
    static constexpr float header = 24.0f;
    static constexpr float row = 22.0f;
    static constexpr float bottom = 6.0f;
    static constexpr float pin_radius = 5.0f;

    /// A node's pin rows: the longer of its two pin lists.
    static int pin_rows(const CanvasNode& node);

    /// A node's size.
    static retroeng::Vec2 size(const CanvasNode& node);

    /// A pin's centre: on the node's left (in) or right (out) edge, in the
    /// middle of its row.
    static retroeng::Vec2 pin(const CanvasNode& node, PinSide side, int index,
                              const retroeng::Vec2& offset = {});

    /// The top left of parameter row `index`.
    static retroeng::Vec2 param_row(const CanvasNode& node, int index,
                                    const retroeng::Vec2& offset = {});

    /// A link's cubic Bezier from `from` to `to`.
    static GraphCurve curve(const retroeng::Vec2& from,
                            const retroeng::Vec2& to);

    /// The pin under `at` (graph units) at zoom `zoom`; the topmost node's
    /// first.
    static std::optional<CanvasPin> hit_pin(
        const std::vector<CanvasNode>& nodes, const retroeng::Vec2& at,
        float zoom,
        const std::function<retroeng::Vec2(int)>& offset = {});

    /// The topmost node whose box holds `at`.
    static std::optional<int> hit_node(
        const std::vector<CanvasNode>& nodes, const retroeng::Vec2& at,
        const std::function<retroeng::Vec2(int)>& offset = {});

    /// The link whose curve passes within a few pixels of `at`; the nearest
    /// when several do.
    static std::optional<CanvasLink> hit_link(
        const std::vector<CanvasNode>& nodes,
        const std::vector<CanvasLink>& links, const retroeng::Vec2& at,
        float zoom);

    /// The nodes whose box meets the rectangle between `a` and `b` (any two
    /// corners).
    static std::vector<int> in_box(const std::vector<CanvasNode>& nodes,
                                   const retroeng::Vec2& a,
                                   const retroeng::Vec2& b);

    /// The box around `ids`' nodes (all nodes when null); nullopt when there
    /// are none.
    static std::optional<std::pair<retroeng::Vec2, retroeng::Vec2>> bounds(
        const std::vector<CanvasNode>& nodes,
        const std::vector<int>* ids = nullptr);

    /// A point of the cubic Bezier at `t` (0..1).
    static retroeng::Vec2 at(const GraphCurve& curve, float t);

    /// The nodes by id (the pointers are the vector's; it must outlive the
    /// map).
    static std::map<int, const CanvasNode*> by_id(
        const std::vector<CanvasNode>& nodes);

private:
    // A pin catches the pointer this many radii out (at least min_pin_pixels
    // on screen); a link this many pixels either side.
    static constexpr float pin_reach = 2.0f;
    static constexpr float min_pin_pixels = 8.0f;
    static constexpr float link_reach = 6.0f;

    // A link's curve: its tangents run this share of the horizontal gap out of
    // each pin, at least min_tangent.
    static constexpr float tangent_share = 0.5f;
    static constexpr float min_tangent = 40.0f;
    static constexpr int curve_steps = 24;

    static std::optional<CanvasPin> hit(const CanvasNode& node, PinSide side,
                                        int count, const retroeng::Vec2& at,
                                        float reach,
                                        const retroeng::Vec2& shift);
    /// The distance from a point to the curve, as a polyline of CurveSteps
    /// segments.
    static float distance(const GraphCurve& curve, const retroeng::Vec2& p);
    static float segment(const retroeng::Vec2& a, const retroeng::Vec2& b,
                         const retroeng::Vec2& p);
};

}  // namespace skynet::editor
