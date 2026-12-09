#pragma once

// The MCP tools of missions and maps: what the Open Mission window, the
// Outliner's instances and File > New do.

#include "retroeng/core/json.h"
#include "retroeng/editor/mcp_result.h"
#include "formats/game_data.h"

namespace skynet::editor {

class EditorCamera;
class EditorSession;
class McpCalls;
class McpRegistrar;
class MissionBrowser;
class MissionOpener;
class NewMapWindows;
class SaveSlot;
class ShownLevel;
class UnsavedPrompt;

class McpMissionTools {
public:
    McpMissionTools(EditorSession& session, ShownLevel& shown,
                    EditorCamera& camera, SaveSlot& save_slot,
                    MissionOpener& opener, UnsavedPrompt& prompt,
                    MissionBrowser& missions, NewMapWindows& new_maps,
                    McpCalls& calls);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult list_missions(const retroeng::JsonItem& a);
    retroeng::editor::McpResult open_mission(const retroeng::JsonItem& a);
    retroeng::editor::McpResult get_mission();
    retroeng::editor::McpResult list_maps();
    retroeng::editor::McpResult open_map(const retroeng::JsonItem& a);
    retroeng::editor::McpResult new_map(const retroeng::JsonItem& a);
    retroeng::editor::McpResult new_mission(const retroeng::JsonItem& a);
    /// The data set a call names (default the one shown).
    formats::GameKind game_of(const retroeng::JsonItem& a);
    retroeng::JsonItem mission_json();

    EditorSession& session_;
    ShownLevel& shown_;
    EditorCamera& camera_;
    SaveSlot& save_slot_;
    MissionOpener& opener_;
    UnsavedPrompt& prompt_;
    MissionBrowser& missions_;
    NewMapWindows& new_maps_;
    McpCalls& calls_;
};

}  // namespace skynet::editor
