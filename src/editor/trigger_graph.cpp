#include "editor/trigger_graph.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "editor/edit_document.h"
#include "editor/trigger_text.h"

namespace skynet::editor {

namespace {

using behaviour::ActKind;
using behaviour::ActRules;
using formats::MapEntity;
using formats::MapFile;
using trigger_text::number;

NodeBody body_of(const MapEntity& e) {
    switch (e.variant()) {
        case formats::MapEntityVariant::Mesh:
            return NodeBody::Mesh;
        case formats::MapEntityVariant::Light:
            return NodeBody::Light;
        default:
            return e.marker_type >= 0 ? NodeBody::Marker : NodeBody::Sprite;
    }
}

GraphParam bit_param(const char* name, const MapEntity& e, int mask) {
    GraphParam p;
    p.name = name;
    p.type = ParamType::Bool;
    p.value = (e.state_byte & mask) != 0 ? 1 : 0;
    p.min = 0;
    p.max = 1;
    p.field = "state";
    p.mask = mask;
    return p;
}

GraphParam int_param(std::string name, int value, int min, int max,
                     std::string field) {
    GraphParam p;
    p.name = std::move(name);
    p.type = ParamType::Int;
    p.value = value;
    p.min = min;
    p.max = max;
    p.field = std::move(field);
    return p;
}

// A sprite's per-use words (sub+2, sub+4) as its act reads them.
std::vector<GraphParam> sprite_params(const MapEntity& e, ActKind kind) {
    constexpr int u16_max = 0xFFFF;
    constexpr int map_max = 999;
    constexpr int state_max = 255;
    switch (kind) {
        case ActKind::Exit:
            return {int_param("map", e.param16, 0, map_max, "param16"),
                    int_param("arrival set", e.param8, 0, state_max, "param8")};
        case ActKind::Voice:
            return {int_param("voice line", e.param16, 0, u16_max, "param16")};
        case ActKind::SoundLoop:
            return {int_param("sound", e.param16, 0, u16_max, "param16")};
        case ActKind::Spawn:
            return {int_param("robot type", e.param16, 0, u16_max, "param16")};
        default:
            return {};
    }
}

// The parameters of any record under its own act.
std::vector<GraphParam> params_of(const MapEntity& e, NodeBody body,
                                  const ActInfo& info) {
    if (body == NodeBody::Marker) {
        return {};
    }

    constexpr int u16_max = 0xFFFF;
    std::vector<GraphParam> list = info.fixed;
    list.push_back(bit_param("armed", e, 1));
    list.push_back(bit_param("on every hit", e, 2));
    list.push_back(bit_param("on death", e, 4));
    switch (body) {
        case NodeBody::Mesh:
            list.push_back(bit_param("wall button", e, ActRules::wall_button_bit));
            list.push_back(bit_param("walk-on pad", e, ActRules::pad_bit));
            list.push_back(
                int_param("hit points", e.hit_points, 0, u16_max, "hitPoints"));
            if (e.link) {
                list.push_back(int_param("destroy type", e.link->destroy_type, 0,
                                         255, "destroyType"));
                list.push_back(int_param("destroy param", e.link->destroy_param,
                                         -32768, 32767, "destroyParam"));
            }
            break;
        case NodeBody::Light:
            list.push_back(int_param("intensity", e.light_intensity, 0, u16_max,
                                     "light"));
            list.push_back(
                int_param("enable", e.light_enable, 0, u16_max, "lightEnable"));
            break;
        case NodeBody::Sprite:
            for (GraphParam& p : sprite_params(e, info.kind)) {
                list.push_back(std::move(p));
            }
            break;
        case NodeBody::Marker:
            break;
    }
    return list;
}

std::vector<GraphParam> params_of(const MapEntity& e) {
    return body_of(e) == NodeBody::Marker
               ? std::vector<GraphParam>{}
               : params_of(e, body_of(e), ActCatalog::info(e.act_type));
}

}  // namespace

bool GraphNode::is_source() const {
    return std::any_of(modes.begin(), modes.end(),
                       [](const std::string& mode) { return mode != "chain"; });
}

const GraphParam* GraphNode::param(std::string_view name) const {
    for (const GraphParam& p : params) {
        if (p.name == name) {
            return &p;
        }
    }
    return nullptr;
}

const GraphNode* TriggerGraph::node(int id) const {
    for (const GraphNode& n : nodes) {
        if (n.id == id) {
            return &n;
        }
    }
    return nullptr;
}

namespace {

// True when record e belongs in the graph: it links or is linked, or carries an
// act that does something on its own or when reached (not a pickup, loop, light
// act on a non-light, inert or empty act unless linked).
bool wanted(const MapEntity& e, const std::set<int>& incoming) {
    if (e.link_next > 0 || incoming.count(e.file_offset) != 0) {
        return true;
    }
    if (e.marker_type >= 0 || e.act_type == 0) {
        return false;
    }
    const ActKind kind =
        ActRules::rule(e.act_type, static_cast<int>(e.variant())).kind;
    return kind != ActKind::Pickup && kind != ActKind::SoundLoop &&
           kind != ActKind::Inert && kind != ActKind::None;
}

std::optional<GraphExit> exit_of(const EditDocument& doc,
                                 const std::optional<std::string>& instance,
                                 const MapEntity& e) {
    const retroeng::WorldLink* link =
        instance && doc.mission()
            ? doc.mission()->world().link(*instance, e.file_offset)
            : nullptr;
    if (link == nullptr) {
        return GraphExit{e.param16, e.param8, std::nullopt, e.param16 == 0,
                         false};
    }
    return GraphExit{e.param16, link->arrival, link->to, link->back, true};
}

// A node's readable line: what its act does with this record ("exit to MAP.212
// set 0", "voice 21029").
std::string label_of(const MapEntity& e, NodeBody body, const ActInfo& info,
                     const std::optional<GraphExit>& exit) {
    if (body == NodeBody::Marker) {
        return e.marker_type == 2
                   ? "robot type " + number(e.enemy_type) + " (path)"
                   : "marker " + number(e.marker_type);
    }
    switch (info.kind) {
        case ActKind::Exit:
            if (exit && exit->mission_link) {
                return exit->back ? "exit back"
                       : !exit->instance
                           ? "exit (closed)"
                           : "exit to " + *exit->instance + " set " +
                                 number(exit->arrival);
            }
            return e.param16 == 0
                       ? "exit back set " + number(e.param8)
                       : "exit to MAP." + number(e.param16) + " set " +
                             number(e.param8);
        case ActKind::Voice:
            return "voice " + number(e.param16);
        case ActKind::SoundLoop:
            return "sound loop " + number(e.param16);
        case ActKind::Spawn:
            return "spawn type " + number(e.param16);
        case ActKind::Light:
            if (e.variant() != formats::MapEntityVariant::Light) {
                return TriggerChains::act_text(info.id) +
                       " (no light: inert)";
            }
            return TriggerChains::act_text(info.id);
        default:
            return TriggerChains::act_text(info.id);
    }
}

std::vector<GraphNode> nodes_of(const EditDocument& doc,
                                const std::optional<std::string>& instance,
                                const MapFile& map) {
    std::map<int, std::vector<int>> incoming;
    for (const MapEntity& e : map.entities()) {
        const int n = TriggerChains::next_of(map, e);
        if (n >= 0) {
            incoming[n].push_back(e.file_offset);
        }
    }
    std::set<int> linked;
    for (const auto& [key, list] : incoming) {
        (void)list;
        linked.insert(key);
    }

    std::vector<const MapEntity*> sorted;
    for (const MapEntity& e : map.entities()) {
        sorted.push_back(&e);
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const MapEntity* a, const MapEntity* b) {
                  return a->file_offset < b->file_offset;
              });

    std::vector<GraphNode> nodes;
    for (const MapEntity* e : sorted) {
        if (!wanted(*e, linked)) {
            continue;
        }
        const NodeBody body = body_of(*e);
        const int act = body == NodeBody::Marker ? 0 : e->act_type;
        const ActInfo& info = ActCatalog::info(act);
        const std::string kind = TriggerVerifier::kind_name(*e);
        const bool has_incoming = linked.count(e->file_offset) != 0;
        const bool has_exit = info.kind == ActKind::Exit &&
                              body != NodeBody::Marker;
        GraphNode node;
        node.id = e->file_offset;
        node.title = TriggerChains::label(map, *e);
        node.body = body;
        node.act = act;
        node.info = info;
        node.modes = TriggerVerifier::modes(*e, kind, has_incoming);
        node.exit = has_exit ? exit_of(doc, instance, *e) : std::nullopt;
        node.label = label_of(*e, body, info, node.exit);
        node.params = params_of(*e, body, info);
        node.next = TriggerChains::next_of(map, *e);
        const auto into = incoming.find(e->file_offset);
        node.in = into != incoming.end() ? into->second : std::vector<int>{};
        nodes.push_back(std::move(node));
    }
    return nodes;
}

}  // namespace

TriggerGraph TriggerGraph::build(EditDocument& doc, const std::string& layer) {
    const MapFile& map = doc.map(layer);
    std::optional<std::string> instance;
    if (doc.mission() != nullptr) {
        for (const retroeng::WorldInstance& i :
             doc.mission()->world().instances()) {
            if (i.layer == layer) {
                instance = i.id;
                break;
            }
        }
    }

    TriggerGraph graph;
    graph.layer = layer;
    graph.map_number = doc.map_number(layer);
    graph.nodes = nodes_of(doc, instance, map);
    for (const GraphNode& n : graph.nodes) {
        if (n.next >= 0) {
            graph.edges.push_back(GraphEdge{n.id, n.next, n.family()});
        }
    }

    graph.issues = graph_checks_run(doc, instance, map, graph.nodes);
    const MapFile& base = doc.base_map(layer);
    const std::vector<GraphNode> base_nodes = nodes_of(doc, instance, base);
    const std::vector<GraphIssue> base_issues =
        graph_checks_run(doc, instance, base, base_nodes);
    std::set<std::pair<std::string, int>> in_dos;
    for (const GraphIssue& issue : base_issues) {
        in_dos.insert({issue.code, issue.node});
    }
    for (GraphIssue& issue : graph.issues) {
        if (issue.level == ValidationLevel::Error &&
            in_dos.count({issue.code, issue.node}) != 0) {
            issue.level = ValidationLevel::Warning;
            issue.text += " (as in the DOS map)";
        }
    }
    std::stable_sort(graph.issues.begin(), graph.issues.end(),
                     [](const GraphIssue& a, const GraphIssue& b) {
                         if (a.level != b.level) {
                             return a.level < b.level;
                         }
                         return a.node < b.node;
                     });
    return graph;
}

std::vector<GraphParam> graph_params(const MapEntity& entity) {
    return params_of(entity);
}

}  // namespace skynet::editor
