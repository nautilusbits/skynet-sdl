#include "editor/mcp_graph_tools.h"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/mcp_result.h"
#include "editor/editor_camera.h"
#include "editor/editor_session.h"
#include "editor/graph_view.h"
#include "editor/mcp_args.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_registrar.h"
#include "editor/trigger_graph.h"
#include "editor/trigger_graph_panel.h"
#include "editor/trigger_graph_window.h"

namespace skynet::editor {

namespace {

using mcp_args::flag;
using mcp_args::integer;
using mcp_args::opt_int;
using mcp_args::opt_text;
using mcp_args::text;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

int rounded(float value) {
    return static_cast<int>(std::nearbyint(value));
}

const char* node_body_lower(NodeBody body) {
    switch (body) {
        case NodeBody::Mesh:
            return "mesh";
        case NodeBody::Light:
            return "light";
        case NodeBody::Sprite:
            return "sprite";
        case NodeBody::Marker:
            return "marker";
    }
    return "sprite";
}

const char* param_type_lower(ParamType type) {
    switch (type) {
        case ParamType::Int:
            return "int";
        case ParamType::Bool:
            return "bool";
        case ParamType::Map:
            return "map";
        case ParamType::Text:
            return "text";
    }
    return "int";
}

const char* validation_level_lower(ValidationLevel level) {
    switch (level) {
        case ValidationLevel::Error:
            return "error";
        case ValidationLevel::Warning:
            return "warning";
        case ValidationLevel::Info:
            return "info";
    }
    return "info";
}

const char* link_family_name(LinkFamily family) {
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

JsonItem node_json(const GraphNode& node, bool full) {
    JsonItem item = JsonItem::new_object();
    item.add("id", node.id);
    item.add("title", node.title);
    item.add("does", node.label);
    item.add("body", node_body_lower(node.body));
    item.add("act", node.act);
    item.add("actName", node.info.name);
    item.add("next", node.next);
    JsonItem in = JsonItem::new_array();
    for (const int key : node.in) {
        in.add(key);
    }
    item.add("in", std::move(in));
    JsonItem modes = JsonItem::new_array();
    for (const std::string& mode : node.modes) {
        modes.add(mode);
    }
    item.add("modes", std::move(modes));
    if (node.exit) {
        JsonItem exit = JsonItem::new_object();
        exit.add("map", node.exit->map);
        exit.add("arrival", node.exit->arrival);
        exit.add("instance", JsonItem::string_value(node.exit->instance));
        exit.add("back", node.exit->back);
        item.add("exit", std::move(exit));
    }
    if (full) {
        JsonItem params = JsonItem::new_array();
        for (const GraphParam& param : node.params) {
            JsonItem row = JsonItem::new_object();
            row.add("name", param.name);
            row.add("type", param_type_lower(param.type));
            row.add("value", param.value);
            row.add("min", param.min);
            row.add("max", param.max);
            row.add("fixed", param.read_only());
            row.add("text", param.text);
            params.add(std::move(row));
        }
        item.add("params", std::move(params));
    }
    return item;
}

JsonItem issue_json(const GraphIssue& issue) {
    JsonItem item = JsonItem::new_object();
    item.add("node", issue.node);
    item.add("level", validation_level_lower(issue.level));
    item.add("code", issue.code);
    item.add("text", issue.text);
    return item;
}

}  // namespace

McpGraphTools::McpGraphTools(EditorSession& session, EditorCamera& camera,
                             TriggerGraphPanel& graph, McpCalls& calls)
    : session_(session), camera_(camera), graph_(graph), calls_(calls) {}

void McpGraphTools::add_to(McpRegistrar& to) {
    to.tool("graph_get",
            "The trigger graph of an instance's map: nodes (act, next, the "
            "records leading in, how the player sets it off), edges, issues.",
            {{"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false},
             {"node", "integer", "only this node, with its parameters", false},
             {"full", "boolean", "every node's parameters too", false}},
            [this](const JsonItem& a) { return get(a); });

    to.tool("graph_connect",
            "Links node from's next to node to (replacing its old next): one "
            "undo step.",
            {{"from", "integer", "the node whose next is set", true},
             {"to", "integer", "the node it leads to", true},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return connect(a); });

    to.tool("graph_disconnect",
            "Cuts node from's next (its chain ends there): one undo step.",
            {{"from", "integer", "the node", true},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return disconnect(a); });

    to.tool("graph_set_act",
            "Gives a node an act (id from the act table; a mesh without a link "
            "record gets one): one undo step.",
            {{"node", "integer", "the node's entity key", true},
             {"act", "integer", "the act id (e.g. 239 = 0xEF use gate)", true},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return set_act(a); });

    to.tool("graph_set_param",
            "Sets a node's parameter (graph_get with node lists them; a fixed "
            "one changes with the act): one undo step.",
            {{"node", "integer", "the node's entity key", true},
             {"name", "string", "the parameter", true},
             {"value", "integer", "its value (a bool 0 or 1)", true},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return set_param(a); });

    to.tool("graph_add",
            "Adds a node: a logic sprite (or a mesh of model) with an act at a "
            "DOS position (default before the camera); a trigger starts armed. "
            "One undo step.",
            {{"act", "integer", "the act id", true},
             {"x", "integer", "DOS x", false},
             {"y", "integer", "DOS y", false},
             {"z", "integer", "DOS z", false},
             {"model", "string",
              "a mesh node's model name (default: a logic sprite)", false},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return add_node(a); });

    to.tool(
        "graph_delete",
        "Deletes a node; the links into it go on to its next (splice) or end "
        "(cut): one undo step.",
        {{"node", "integer", "the node's entity key", true},
         {"rewire", "string", "splice or cut (default splice)", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return remove(a); });

    to.tool(
        "graph_verify",
        "The Trigger graph's Verify: every chain the layer adds or changes, "
        "each start fired on a headless copy of the edited map by the game's "
        "verifier (PASS / FAIL with what happened), and the graph's issues.",
        {{"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return verify(a); });
}

McpResult McpGraphTools::get(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    TriggerGraph graph = TriggerGraph::build(*session_.doc(), layer);
    const std::optional<int> only = opt_int(a, "node");
    if (only && graph.node(*only) == nullptr) {
        throw std::runtime_error("@" + std::to_string(*only) +
                                 " is not a node of the graph");
    }
    const bool full = only.has_value() || flag(a, "full");

    JsonItem nodes = JsonItem::new_array();
    for (const GraphNode& node : graph.nodes) {
        if (only && node.id != *only) {
            continue;
        }
        nodes.add(node_json(node, full));
    }
    JsonItem edges = JsonItem::new_array();
    for (const GraphEdge& edge : graph.edges) {
        if (only && edge.from != *only && edge.to != *only) {
            continue;
        }
        JsonItem row = JsonItem::new_object();
        row.add("from", edge.from);
        row.add("to", edge.to);
        row.add("family", link_family_name(edge.family));
        edges.add(std::move(row));
    }
    JsonItem issues = JsonItem::new_array();
    for (const GraphIssue& issue : graph.issues) {
        if (only && issue.node != *only) {
            continue;
        }
        issues.add(issue_json(issue));
    }
    JsonItem result = JsonItem::new_object();
    result.add("layer", graph.layer);
    result.add("map", graph.map_number);
    result.add("nodes", std::move(nodes));
    result.add("edges", std::move(edges));
    result.add("issues", std::move(issues));
    return McpResult::json(std::move(result));
}

McpResult McpGraphTools::connect(const JsonItem& a) {
    const int from = integer(a, "from");
    const int to = integer(a, "to");
    return graph_edit(a, [this, from, to](const std::string& layer) {
        GraphEdits::connect(*session_.doc(), layer, from, to);
    });
}

McpResult McpGraphTools::disconnect(const JsonItem& a) {
    const int from = integer(a, "from");
    return graph_edit(a, [this, from](const std::string& layer) {
        GraphEdits::disconnect(*session_.doc(), layer, from);
    });
}

McpResult McpGraphTools::set_act(const JsonItem& a) {
    const int node = integer(a, "node");
    const int act = integer(a, "act");
    return graph_edit(a, [this, node, act](const std::string& layer) {
        GraphEdits::set_act(*session_.doc(), layer, node, act);
    });
}

McpResult McpGraphTools::set_param(const JsonItem& a) {
    const int node = integer(a, "node");
    const std::string name = text(a, "name");
    const int value = integer(a, "value");
    return graph_edit(a, [this, node, name, value](const std::string& layer) {
        GraphEdits::set_param(*session_.doc(), layer, node, name, value);
    });
}

McpResult McpGraphTools::add_node(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const int act = integer(a, "act");
    const std::optional<std::string> model = opt_text(a, "model");
    // Before the camera, as the graph window's menu puts a new node.
    const retroeng::Vec3 ahead = camera_.eye + camera_.forward() * 256.0f;
    const int x = opt_int(a, "x").value_or(rounded(ahead.x));
    const int y = opt_int(a, "y").value_or(rounded(-ahead.y));
    const int z = opt_int(a, "z").value_or(rounded(-ahead.z));
    return calls_.edited([this, layer, act, model, x, y, z]() {
        const int id = GraphEdits::add_node(
            *session_.doc(), layer, act,
            model ? NewNodeBody::Mesh : NewNodeBody::Logic, x, y, z, model);
        TriggerGraph graph = TriggerGraph::build(*session_.doc(), layer);
        const GraphNode* const node = graph.node(id);
        if (node == nullptr) {
            throw std::runtime_error("the node was not added");
        }
        JsonItem item = JsonItem::new_object();
        item.add("node", node_json(*node, true));
        return item;
    });
}

McpResult McpGraphTools::remove(const JsonItem& a) {
    const int node = integer(a, "node");
    const std::optional<std::string> rewire = opt_text(a, "rewire");
    const Rewire mode =
        rewire && *rewire == "cut" ? Rewire::Cut : Rewire::Splice;
    return graph_edit(a, [this, node, mode](const std::string& layer) {
        GraphEdits::delete_node(*session_.doc(), layer, node, mode);
    });
}

McpResult McpGraphTools::verify(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    graph_.ensure_window();
    const std::string summary = graph_.window()->verify();
    const std::vector<CanvasChain> empty;
    const std::vector<CanvasChain>& chains =
        graph_.window()->results() ? *graph_.window()->results() : empty;
    JsonItem list = JsonItem::new_array();
    bool passed = true;
    for (const CanvasChain& chain : chains) {
        JsonItem row = JsonItem::new_object();
        row.add("name", chain.name);
        row.add("passed", chain.passed);
        row.add("text", chain.text);
        JsonItem nodes = JsonItem::new_array();
        for (const int node : chain.nodes) {
            nodes.add(node);
        }
        row.add("nodes", std::move(nodes));
        list.add(std::move(row));
        passed = passed && chain.passed;
    }
    TriggerGraph graph = TriggerGraph::build(*session_.doc(), layer);
    JsonItem issues = JsonItem::new_array();
    for (const GraphIssue& issue : graph.issues) {
        issues.add(issue_json(issue));
    }
    JsonItem result = JsonItem::new_object();
    result.add("summary", summary);
    result.add("passed", passed);
    result.add("chains", std::move(list));
    result.add("issues", std::move(issues));
    return McpResult::json(std::move(result));
}

McpResult McpGraphTools::graph_edit(
    const JsonItem& a,
    const std::function<void(const std::string& layer)>& edit) {
    const std::string layer = calls_.layer(a);
    return calls_.edited([this, layer, edit]() {
        edit(layer);
        JsonItem item = JsonItem::new_object();
        item.add(
            "issues",
            static_cast<int>(
                TriggerGraph::build(*session_.doc(), layer).issues.size()));
        return item;
    });
}

}  // namespace skynet::editor
