#pragma once

// What the MCP tools of every topic share: an edit as the agent's undo step,
// and the layer of the instance a call names.

#include <functional>
#include <string>

#include "retroeng/editor/mcp_result.h"

namespace retroeng {
class JsonItem;
}

namespace skynet::editor {

class EditorSession;
class MissionOpener;
class SaveSlot;
class ShownLevel;

class McpCalls {
public:
    McpCalls(EditorSession& session, ShownLevel& shown, MissionOpener& opener,
             SaveSlot& save_slot);

    /// One edit of the document as the agent's step, the answer said whether
    /// the history took it and what an undo would be called.
    retroeng::editor::McpResult edited(
        const std::function<retroeng::JsonItem()>& edit);

    /// {"result": message}
    static retroeng::JsonItem said(const std::string& message);

    /// The layer of the instance a call names (default the shown one), shown
    /// first so the view follows.
    std::string layer(const retroeng::JsonItem& a);

    /// Makes `mod` the mod a save writes to (Save As's choice); throws the
    /// reason it cannot be.
    void use_save_mod(const std::string& mod);

private:
    EditorSession& session_;
    ShownLevel& shown_;
    MissionOpener& opener_;
    SaveSlot& save_slot_;
};

}  // namespace skynet::editor
