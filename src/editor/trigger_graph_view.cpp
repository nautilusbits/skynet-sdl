#include "editor/trigger_graph_view.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <system_error>
#include <utility>

#include "retroeng/core/log.h"
#include "editor/edit_document.h"
#include "editor/editor_world.h"
#include "editor/graph_layout.h"
#include "assets/mods/map_layer.h"

namespace skynet::editor {

namespace {

using formats::MapEntity;
using formats::MapFile;

const std::vector<ParamChoice>& acts() {
    static const std::vector<ParamChoice> list = [] {
        std::vector<ParamChoice> choices;
        for (const ActInfo& act : ActCatalog::all()) {
            choices.push_back(ParamChoice{act.id, act.name});
        }
        return choices;
    }();
    return list;
}

const std::vector<ParamChoice>& off_on() {
    static const std::vector<ParamChoice> list = {
        ParamChoice{0, "off"}, ParamChoice{1, "on"}};
    return list;
}

std::string family_name(LinkFamily family) {
    switch (family) {
        case LinkFamily::Trigger:
            return "Trigger";
        case LinkFamily::Mover:
            return "Mover";
        case LinkFamily::Light:
            return "Light";
        case LinkFamily::Exit:
            return "Exit";
        case LinkFamily::Mission:
            return "Mission";
        case LinkFamily::Destruction:
            return "Destruction";
        case LinkFamily::Sound:
            return "Sound";
        case LinkFamily::Other:
            return "Other";
    }
    return "Other";
}

const std::vector<CanvasNodeKind>& new_kinds() {
    static const std::vector<CanvasNodeKind> list = [] {
        std::vector<CanvasNodeKind> kinds;
        for (const ActInfo& act : ActCatalog::all()) {
            if (act.id == 0) {
                continue;
            }
            kinds.push_back(CanvasNodeKind{std::to_string(act.id),
                                           TriggerChains::act_title(act.id),
                                           family_name(act.family)});
        }
        std::stable_sort(kinds.begin(), kinds.end(),
                         [](const CanvasNodeKind& a, const CanvasNodeKind& b) {
                             return a.category < b.category;
                         });
        return kinds;
    }();
    return list;
}

std::string at_node(int id) { return "@" + std::to_string(id); }

}  // namespace

TriggerGraphView::TriggerGraphView(
    EditDocument& doc, std::string layer,
    std::function<retroeng::Vec3()> new_at,
    std::function<std::vector<CanvasChain>(const TriggerGraph&)> verify)
    : doc_(&doc),
      layer_(std::move(layer)),
      new_at_(std::move(new_at)),
      verify_(std::move(verify)) {}

TriggerGraph& TriggerGraphView::graph() {
    ensure();
    return *graph_;
}

void TriggerGraphView::ensure() {
    // The document's callbacks are single-slot (the app owns them); an edit
    // replaces one of these objects instead.
    const void* layer_identity =
        static_cast<const void*>(&doc_->layer(layer_));
    const void* mission_identity = doc_->mission().get();
    const void* layout_identity =
        static_cast<const void*>(&doc_->layouts().stored(layer_));
    if (graph_ && layer_identity == layer_identity_ &&
        mission_identity == mission_identity_ &&
        layout_identity == layout_identity_) {
        return;
    }

    TriggerGraph graph = TriggerGraph::build(*doc_, layer_);
    const std::map<int, retroeng::Vec2> at = doc_->layouts().resolve(graph);

    nodes_.clear();
    links_.clear();
    issues_.clear();
    nodes_.reserve(graph.nodes.size());
    for (const GraphNode& n : graph.nodes) {
        const auto found = at.find(n.id);
        const retroeng::Vec2 position =
            found != at.end() ? found->second : retroeng::Vec2{};
        const GraphNode* next = graph.node(n.next);
        nodes_.push_back(
            node_of(n, position, next != nullptr ? &next->title : nullptr));
    }
    for (const GraphEdge& edge : graph.edges) {
        if (graph.node(edge.to) != nullptr) {
            links_.push_back(CanvasLink{edge.from, 0, edge.to, 0});
        }
    }
    for (const GraphIssue& issue : graph.issues) {
        issues_.push_back(
            CanvasIssue{issue.node,
                        issue.level == ValidationLevel::Error
                            ? IssueLevel::Error
                            : IssueLevel::Warning,
                        issue.text});
    }

    graph_ = std::move(graph);
    layer_identity_ = layer_identity;
    mission_identity_ = mission_identity;
    layout_identity_ = layout_identity;
}

const std::vector<CanvasNode>& TriggerGraphView::nodes() {
    ensure();
    return nodes_;
}

const std::vector<CanvasLink>& TriggerGraphView::links() {
    ensure();
    return links_;
}

const std::vector<CanvasIssue>& TriggerGraphView::issues() {
    ensure();
    return issues_;
}

const std::vector<CanvasNodeKind>& TriggerGraphView::kinds() {
    return new_kinds();
}

// ---- edits ----

std::string TriggerGraphView::connect(const CanvasLink& link) {
    return run(
        [&] {
            GraphEdits::connect(*doc_, layer_, link.from_node, link.to_node);
        },
        at_node(link.from_node) + " next -> " + at_node(link.to_node));
}

std::string TriggerGraphView::disconnect(const CanvasLink& link) {
    return run(
        [&] { GraphEdits::disconnect(*doc_, layer_, link.from_node); },
        at_node(link.from_node) + " next cut");
}

std::string TriggerGraphView::relink(const CanvasLink& old_link,
                                     const CanvasLink& link) {
    return run(
        [&] {
            doc_->group("Relink", [&] {
                GraphEdits::disconnect(*doc_, layer_, old_link.from_node);
                GraphEdits::connect(*doc_, layer_, link.from_node,
                                    link.to_node);
            });
        },
        at_node(link.from_node) + " next -> " + at_node(link.to_node));
}

std::string TriggerGraphView::move(const std::vector<int>& nodes,
                                   const retroeng::Vec2& delta) {
    ensure();
    const std::map<int, retroeng::Vec2> at = doc_->layouts().resolve(*graph_);
    std::map<int, retroeng::Vec2> moves;
    for (const int id : nodes) {
        const auto found = at.find(id);
        if (found != at.end()) {
            moves[id] = found->second + delta;
        }
    }
    doc_->layouts().move(layer_, moves);
    // Each drag its own undo step (the layouts merge moves of the same nodes
    // until a drag ends).
    doc_->end_drag();
    return "Trigger graph: moved " + std::to_string(moves.size()) + " nodes";
}

std::string TriggerGraphView::remove(const std::vector<int>& nodes) {
    return run(
        [&] {
            doc_->group("Delete nodes", [&] {
                for (const int id : nodes) {
                    GraphEdits::delete_node(*doc_, layer_, id, Rewire::Splice);
                }
            });
        },
        "deleted " + std::to_string(nodes.size()) + " nodes (links spliced)");
}

std::optional<int> TriggerGraphView::add(const std::string& kind,
                                         const retroeng::Vec2& at) {
    int act = 0;
    const char* const first = kind.data();
    const char* const last = kind.data() + kind.size();
    const std::from_chars_result parsed = std::from_chars(first, last, act);
    if (parsed.ec != std::errc{} || parsed.ptr != last) {
        return std::nullopt;
    }

    try {
        // The entity and its position one undo step.
        const retroeng::Vec3 world = new_at_();
        int id = 0;
        doc_->group_with("Add node", [&]()
                             -> std::unique_ptr<retroeng::editor::UndoCommand> {
            id = GraphEdits::add_node(
                *doc_, layer_, act, NewNodeBody::Logic,
                static_cast<int>(std::nearbyint(world.x)),
                static_cast<int>(std::nearbyint(-world.y)),
                static_cast<int>(std::nearbyint(-world.z)));
            return doc_->layouts().place(
                layer_, std::map<int, retroeng::Vec2>{{id, at}});
        });
        doc_->end_drag();
        return id;
    } catch (const mods::MapLayerException& error) {
        retroeng::Log::warn("Edit",
                            "Trigger graph: " + std::string(error.what()));
        return std::nullopt;
    }
}

std::string TriggerGraphView::set_param(int node, const std::string& key,
                                        std::int64_t value) {
    const int v = static_cast<int>(std::clamp<std::int64_t>(
        value, std::numeric_limits<int>::min(),
        std::numeric_limits<int>::max()));
    if (key == act_key) {
        return run([&] { GraphEdits::set_act(*doc_, layer_, node, v); },
                   at_node(node) + " act " + TriggerChains::act_name(v));
    }
    if (key == next_key && v == 0) {
        return run([&] { GraphEdits::disconnect(*doc_, layer_, node); },
                   at_node(node) + " next cut");
    }
    if (key == next_key) {
        return run([&] { GraphEdits::connect(*doc_, layer_, node, v); },
                   at_node(node) + " next -> " + at_node(v));
    }
    return run(
        [&] { GraphEdits::set_param(*doc_, layer_, node, key, v); },
        at_node(node) + " " + key + " " + std::to_string(v));
}

std::vector<ParamChoice> TriggerGraphView::targets(int node,
                                                   const std::string& key) {
    if (key != next_key) {
        return {};
    }

    const MapFile& map = doc_->map(layer_);
    std::vector<ParamChoice> choices;
    choices.reserve(map.entities().size() + 1);
    choices.push_back(ParamChoice{0, "none"});
    for (const MapEntity& entity : map.entities()) {
        if (entity.file_offset != node) {
            choices.push_back(ParamChoice{entity.file_offset,
                                          EditorWorld::label(map, entity)});
        }
    }
    return choices;
}

std::vector<CanvasChain> TriggerGraphView::verify() {
    if (!verify_) {
        return {};
    }
    return verify_(graph());
}

// ---- the model as canvas nodes ----

float TriggerGraphView::height(const GraphNode& n) {
    return GraphLayout::size(node_of(n, retroeng::Vec2{})).y;
}

CanvasNode TriggerGraphView::node_of(const GraphNode& n,
                                     const retroeng::Vec2& at,
                                     const std::string* next_title) {
    CanvasNode node;
    node.id = n.id;
    node.title = n.title;
    const std::array<float, 4> colour = TriggerChains::colour(n.family());
    node.colour =
        retroeng::Vec4{colour[0], colour[1], colour[2], colour[3]};
    node.position = at;
    node.inputs = {"in"};
    node.outputs = {"next"};

    CanvasParam does;
    does.key = "does";
    does.label = "does";
    does.kind = ParamKind::Label;
    does.value = 0;
    does.text = n.label;
    node.params.push_back(std::move(does));

    if (n.body != NodeBody::Marker) {
        CanvasParam act;
        act.key = act_key;
        act.label = act_key;
        act.kind = ParamKind::Choice;
        act.value = n.act;
        act.choices = acts();
        act.text = n.info.name;
        node.params.push_back(std::move(act));
    }

    CanvasParam next;
    next.key = next_key;
    next.label = next_key;
    next.kind = ParamKind::Entity;
    next.value = std::max(n.next, 0);
    if (n.next < 0) {
        next.text = std::string("none");
    } else if (next_title != nullptr) {
        next.text = *next_title;
    }
    node.params.push_back(std::move(next));

    for (const GraphParam& param : n.params) {
        node.params.push_back(param_of(param));
    }
    return node;
}

CanvasParam TriggerGraphView::param_of(const GraphParam& p) {
    CanvasParam row;
    row.key = p.name;
    row.label = p.name;
    if (p.read_only()) {
        row.kind = ParamKind::Label;
        row.value = p.value;
        row.text = p.type == ParamType::Text ? p.text
                                             : std::to_string(p.value);
        return row;
    }

    if (p.type == ParamType::Bool) {
        row.kind = ParamKind::Choice;
        row.value = p.value;
        row.choices = off_on();
    } else {
        row.kind = ParamKind::Number;
        row.value = p.value;
    }
    return row;
}

std::string TriggerGraphView::run(const std::function<void()>& edit,
                                  const std::string& done) {
    try {
        edit();
        return "Trigger graph: " + done;
    } catch (const mods::MapLayerException& error) {
        return "Trigger graph: " + std::string(error.what());
    }
}

}  // namespace skynet::editor
