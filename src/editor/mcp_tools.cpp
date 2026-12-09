#include "editor/mcp_tools.h"

#include "retroeng/editor/mcp_server.h"
#include "editor/mcp_entity_edits.h"
#include "editor/mcp_entity_tools.h"
#include "editor/mcp_graph_tools.h"
#include "editor/mcp_mission_tools.h"
#include "editor/mcp_session_tools.h"
#include "editor/mcp_table_tools.h"
#include "editor/mcp_terrain_tools.h"

namespace skynet::editor {

void McpTools::add_to(retroeng::editor::McpServer& server) {
    McpRegistrar to(server, scripts_);
    topics_.session.add_to(to);
    topics_.missions.add_to(to);
    topics_.entities.add_to(to);
    topics_.entity_edits.add_to(to);
    topics_.graph.add_to(to);
    topics_.tables.add_to(to);
    topics_.terrain.add_to(to);
}

const McpTools::ScriptTool* McpTools::script_tool(const std::string& name) {
    if (scripts_.empty()) {
        // A --script run without --mcp: the typed tools are registered on a
        // server that never listens, so this step runs them too.
        retroeng::editor::McpServer server;
        add_to(server);
    }
    const auto tool = scripts_.find(name);
    return tool == scripts_.end() ? nullptr : &tool->second;
}

}  // namespace skynet::editor
