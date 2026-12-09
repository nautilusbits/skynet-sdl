#pragma once

// Port of SkyNet.Edit/TriggerGraphView.cs: the canvas's view (GraphView) of
// one layer's TriggerGraph. Nodes placed by GraphLayouts, coloured by act
// family, an "act" combo and the node's parameters as rows; edits through
// GraphEdits and the layouts, each an undo step of the document. Rebuilt when
// the layer, the mission or the layout changes.
//
// The C# view subscribes to EditDocument's LayerChanged/MissionChanged and
// GraphLayouts.Changed. The C++ document has single-slot callbacks that the
// app already owns, so this view instead compares the layer, mission and
// layout identities on every access: an edit replaces one of them.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/graph_view.h"
#include "editor/trigger_graph.h"

namespace skynet::editor {

class EditDocument;

class TriggerGraphView : public GraphView {
public:
    static constexpr const char* act_key = "act";

    /// The next link's row: an entity field (combo, Pick in the view, an
    /// Outliner row dropped on it).
    static constexpr const char* next_key = "next";

    /// `new_at`: the world point a node added from the menu stands on (the
    /// level view's centre). `verify`: runs the game's verifier over the
    /// graph's chains (empty: verify lists nothing).
    TriggerGraphView(EditDocument& doc, std::string layer,
                     std::function<retroeng::Vec3()> new_at,
                     std::function<std::vector<CanvasChain>(const TriggerGraph&)>
                         verify = {});

    const std::string& layer() const { return layer_; }

    /// The model as the canvas shows it now.
    TriggerGraph& graph();

    const std::vector<CanvasNode>& nodes() override;
    const std::vector<CanvasLink>& links() override;
    const std::vector<CanvasIssue>& issues() override;
    const std::vector<CanvasNodeKind>& kinds() override;

    // ---- edits ----

    std::string connect(const CanvasLink& link) override;
    std::string disconnect(const CanvasLink& link) override;
    std::string relink(const CanvasLink& old_link,
                       const CanvasLink& link) override;
    std::string move(const std::vector<int>& nodes,
                     const retroeng::Vec2& delta) override;
    std::string remove(const std::vector<int>& nodes) override;
    std::optional<int> add(const std::string& kind,
                           const retroeng::Vec2& at) override;
    std::string set_param(int node, const std::string& key,
                          std::int64_t value) override;
    std::vector<ParamChoice> targets(int node,
                                     const std::string& key) override;
    std::vector<CanvasChain> verify() override;

    /// The height of `n`'s box on the canvas (the auto layout stacks by it).
    static float height(const GraphNode& n);

private:
    void ensure();

    /// next_title: the next node's title (a next always leads to a node: it has
    /// a link in).
    static CanvasNode node_of(const GraphNode& n, const retroeng::Vec2& at,
                              const std::string* next_title = nullptr);
    static CanvasParam param_of(const GraphParam& p);

    static std::string run(const std::function<void()>& edit,
                           const std::string& done);

    EditDocument* doc_ = nullptr;
    std::string layer_;
    std::function<retroeng::Vec3()> new_at_;
    std::function<std::vector<CanvasChain>(const TriggerGraph&)> verify_;

    std::optional<TriggerGraph> graph_;
    std::vector<CanvasNode> nodes_;
    std::vector<CanvasLink> links_;
    std::vector<CanvasIssue> issues_;

    // What the built graph was made from (see the file comment).
    const void* layer_identity_ = nullptr;
    const void* mission_identity_ = nullptr;
    const void* layout_identity_ = nullptr;
};

}  // namespace skynet::editor
