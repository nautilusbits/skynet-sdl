#pragma once

// The MCP tools of the trigger graph (GraphEdits, the Trigger graph window's
// Verify), each edit one undo step.

#include <functional>
#include <string>

#include "retroeng/editor/mcp_result.h"

namespace retroeng {
class JsonItem;
}

namespace skynet::editor {

class EditorCamera;
class EditorSession;
class McpCalls;
class McpRegistrar;
class TriggerGraphPanel;

class McpGraphTools {
public:
    McpGraphTools(EditorSession& session, EditorCamera& camera,
                  TriggerGraphPanel& graph, McpCalls& calls);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult get(const retroeng::JsonItem& a);
    retroeng::editor::McpResult connect(const retroeng::JsonItem& a);
    retroeng::editor::McpResult disconnect(const retroeng::JsonItem& a);
    retroeng::editor::McpResult set_act(const retroeng::JsonItem& a);
    retroeng::editor::McpResult set_param(const retroeng::JsonItem& a);
    retroeng::editor::McpResult add_node(const retroeng::JsonItem& a);
    retroeng::editor::McpResult remove(const retroeng::JsonItem& a);
    retroeng::editor::McpResult verify(const retroeng::JsonItem& a);
    /// A GraphEdits call as one step; the number of issues after it.
    retroeng::editor::McpResult graph_edit(
        const retroeng::JsonItem& a,
        const std::function<void(const std::string& layer)>& edit);

    EditorSession& session_;
    EditorCamera& camera_;
    TriggerGraphPanel& graph_;
    McpCalls& calls_;
};

}  // namespace skynet::editor
