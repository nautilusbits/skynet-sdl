#pragma once

// The editor's MCP tools, a class per topic, added to a server in their order;
// --script's tool step runs them in-process.

#include <map>
#include <string>

#include "editor/mcp_registrar.h"

namespace retroeng::editor {
class McpServer;
}

namespace skynet::editor {

class McpEntityEdits;
class McpEntityTools;
class McpGraphTools;
class McpMissionTools;
class McpSessionTools;
class McpTableTools;
class McpTerrainTools;

/// The topics, in the order their tools are listed.
struct McpTopics {
    McpSessionTools& session;
    McpMissionTools& missions;
    McpEntityTools& entities;
    McpEntityEdits& entity_edits;
    McpGraphTools& graph;
    McpTableTools& tables;
    McpTerrainTools& terrain;
};

class McpTools {
public:
    using ScriptTool = McpRegistrar::ScriptTool;

    explicit McpTools(const McpTopics& topics) : topics_(topics) {}

    /// The tools added to `server`.
    void add_to(retroeng::editor::McpServer& server);

    /// Tool `name` run in-process; null: there is none.
    const ScriptTool* script_tool(const std::string& name);

private:
    const McpTopics topics_;
    std::map<std::string, ScriptTool> scripts_;
};

}  // namespace skynet::editor
