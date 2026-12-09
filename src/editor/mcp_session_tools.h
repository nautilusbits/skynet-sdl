#pragma once

// The MCP tools of the editor's own session: the save mod and the save, the
// play-test and the screenshot.

#include <future>

#include "retroeng/editor/mcp_result.h"

namespace retroeng {
class JsonItem;
}

namespace skynet::editor {

class EditorSession;
class EditorTables;
class McpCalls;
class McpPlayTest;
class McpRegistrar;
class McpShots;
class MissionSave;
class SaveSlot;

class McpSessionTools {
public:
    McpSessionTools(EditorSession& session, SaveSlot& save_slot,
                    MissionSave& save, EditorTables& tables, McpCalls& calls,
                    McpPlayTest& play_test, McpShots& shots);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult save_target(const retroeng::JsonItem& a);
    retroeng::editor::McpResult save(const retroeng::JsonItem& a);
    std::future<retroeng::editor::McpResult> play(const retroeng::JsonItem& a);
    std::future<retroeng::editor::McpResult> screenshot();

    EditorSession& session_;
    SaveSlot& save_slot_;
    MissionSave& save_;
    EditorTables& tables_;
    McpCalls& calls_;
    McpPlayTest& play_test_;
    McpShots& shots_;
};

}  // namespace skynet::editor
