#pragma once

// The MCP tools of the game tables (TablesWindow's grids), each edit one undo
// step.

#include <functional>
#include <string>

#include "retroeng/editor/mcp_result.h"

namespace retroeng {
class JsonItem;
}

namespace skynet::editor {

class EditorAssets;
class EditorSession;
class EditorTables;
class McpCalls;
class McpRegistrar;
class SaveSlot;
class TableGrid;

class McpTableTools {
public:
    McpTableTools(EditorSession& session, SaveSlot& save_slot,
                  EditorAssets& assets, EditorTables& tables, McpCalls& calls);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult list();
    retroeng::editor::McpResult get(const retroeng::JsonItem& a);
    retroeng::editor::McpResult set(const retroeng::JsonItem& a);
    retroeng::editor::McpResult add_row(const retroeng::JsonItem& a);
    retroeng::editor::McpResult revert(const retroeng::JsonItem& a);
    TableGrid& table_of(const retroeng::JsonItem& a);
    /// A grid edit as one step: the grid's line.
    retroeng::editor::McpResult table_edit(
        const retroeng::JsonItem& a,
        const std::function<std::string(TableGrid&)>& edit);

    EditorSession& session_;
    SaveSlot& save_slot_;
    EditorAssets& assets_;
    EditorTables& tables_;
    McpCalls& calls_;
};

}  // namespace skynet::editor
