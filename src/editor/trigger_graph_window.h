#pragma once

// Port of SkyNet.Edit/TriggerGraphWindow.cs: View > Trigger graph (editor-tools
// plan, T8): the shown level's trigger chains as a node graph (GraphCanvas
// over an GraphView), Blueprint-style. Right-click: add a node; drag pins to
// link; double-click a node: select its entity in the level view. The side
// panel lists the validation issues and the Verify results per chain.
//
//   ┌ [Fit all] [Frame] [Verify]  100%  42 nodes ───────────┬ Issues (2) ────────┐
//   │  ┌──────────┐      ┌──────────┐                       │ ! @1234 no next    │
//   │  │ switch   ●─────►● door     │                       ├ Verify ────────────┤
//   │  └──────────┘      └──────────┘                       │ PASS chain @1234   │
//   └───────────────────────────────────────────────────────┴────────────────────┘

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "editor/graph_canvas.h"
#include "editor/graph_view.h"

struct ImDrawList;
struct ImVec2;

namespace skynet::editor {

class TriggerGraphWindow {
public:
    static constexpr const char* title = "Trigger graph";
    static constexpr const char* window_id = "###TriggerGraph";

    /// The drag and drop payload of an Outliner row of the shown level: the
    /// entity's key (an int).
    static constexpr const char* entity_payload = "SKYNET_ENTITY";

    TriggerGraphWindow(std::function<GraphView*()> view,
                       std::function<void(const std::string&)> log);

    /// The canvas (selection, camera).
    GraphCanvas& canvas() { return canvas_; }

    /// The last Verify's results; null before the first.
    const std::optional<std::vector<CanvasChain>>& results() const {
        return results_;
    }

    /// Raised on a node's double-click: the app selects its entity in the
    /// level view.
    std::function<void(int)> activated;

    /// Selects node `node` and pans to it (the level view's selection).
    void focus(int node);

    /// True while a field's Pick waits for an entity clicked in the level
    /// view.
    bool picking() const { return pick_.has_value(); }

    /// Starts a Pick of entity field `key` of node `node`.
    void begin_pick(int node, const std::string& key);

    /// Ends a Pick without a change (Esc).
    void cancel_pick() { pick_.reset(); }

    /// The level view's click on `entity` during a Pick: the field set (one
    /// undo step), the Pick over; the log line, null when no Pick was on.
    std::optional<std::string> pick(int entity);

    /// Sets entity field `key` of `node` to `entity` (an Outliner row dropped
    /// on it): one undo step; the log line.
    std::string drop(int node, const std::string& key, int entity);

    /// Runs Verify; a summary line.
    std::string verify();

    /// Draws the window; `open` false when closed.
    void draw(bool& open);

private:
    static constexpr const char* add_popup = "##graphAdd";
    static constexpr float side_width = 280.0f;
    static constexpr float grid_step = 32.0f;
    static constexpr float min_grid_pixels = 12.0f;
    static constexpr int grid_major = 8;
    static constexpr int grid_spread = 4;

    // Node text is this tall (graph units); rows below min_widget_zoom show
    // text, below min_text_zoom only titles.
    static constexpr float text_height = 14.0f;
    static constexpr float min_widget_zoom = 0.55f;
    static constexpr float min_text_zoom = 0.3f;
    static constexpr float rounding = 6.0f;
    static constexpr float label_share = 0.42f;
    static constexpr float inset = 8.0f;
    static constexpr float issue_thickness = 2.5f;
    static constexpr float select_thickness = 2.0f;
    static constexpr float link_thickness = 2.5f;

    void toolbar(GraphView& view);
    void canvas_area(GraphView& view, const ImVec2& size);
    static CanvasInput input();
    void request(GraphView& view, const CanvasRequest& request);
    /// Lines every GridStep units, every GridMajor-th brighter; spread out when
    /// zoomed far out.
    void grid(ImDrawList& draw, const ImVec2& origin, const ImVec2& size);
    void links(ImDrawList& draw, GraphView& view,
               const std::map<int, const CanvasNode*>& by_id);
    void curve(ImDrawList& draw, const retroeng::Vec2& a,
               const retroeng::Vec2& b, const retroeng::Vec4& colour,
               float thickness);
    void overlay(ImDrawList& draw, GraphView& view,
                 const std::map<int, const CanvasNode*>& by_id);
    void node(ImDrawList& draw, GraphView& view, const CanvasNode& n,
              const std::vector<CanvasIssue>& issues, const ImVec2& origin,
              const ImVec2& area);
    void outline(ImDrawList& draw, const CanvasNode& n,
                 const std::vector<CanvasIssue>& issues, const ImVec2& min,
                 const ImVec2& max, float rounding);
    void pins(ImDrawList& draw, GraphView& view, const CanvasNode& n,
              const retroeng::Vec2& shift);
    void params(ImDrawList& draw, GraphView& view, const CanvasNode& n,
                const retroeng::Vec2& shift);
    static std::string value_text(const CanvasParam& p);
    void field(GraphView& view, const CanvasNode& n, const CanvasParam& p);
    void entity(GraphView& view, const CanvasNode& n, const CanvasParam& p);
    void number(GraphView& view, const CanvasNode& n, const CanvasParam& p);
    void combo(GraphView& view, const CanvasNode& n, const CanvasParam& p,
               const std::vector<ParamChoice>* choices);
    void add_menu(GraphView& view);
    void add(GraphView& view, const CanvasNodeKind& kind);
    void side(GraphView& view);
    void issues(GraphView& view);
    void verified(GraphView& view);
    void problems(GraphView& view, const CanvasChain& chain, int index);

    std::function<GraphView*()> view_;
    std::function<void(const std::string&)> log_;
    GraphCanvas canvas_;
    retroeng::Vec2 add_at_;
    std::string add_filter_;
    std::string pick_filter_;
    std::optional<std::pair<int, std::string>> editing_;
    int edit_value_ = 0;
    // A field's Pick: the next entity clicked in the level view sets it.
    std::optional<std::pair<int, std::string>> pick_;
    std::optional<std::vector<CanvasChain>> results_;
};

}  // namespace skynet::editor
