#pragma once

// The MCP tools that place, move, copy, delete and select entities: what the
// Place panel and Edit > Arrange do, each edit one undo step. Positions: an
// entity's x, y, z are its DOS record's (the Details panel's); entity_place
// takes a world floor point (x east, y up, z = -DOS z).

#include <vector>

#include "retroeng/editor/mcp_result.h"
#include "editor/entity_details.h"
#include "formats/map_file.h"

namespace retroeng {
class JsonItem;
}
namespace skynet::formats {
class MapFile;
}

namespace skynet::editor {

class EditorSession;
class McpCalls;
class McpRegistrar;
class MissionOpener;
class Selection;
class ShownLevel;
class ViewPicker;

class McpEntityEdits {
public:
    McpEntityEdits(EditorSession& session, ShownLevel& shown,
                   Selection& selection, MissionOpener& opener,
                   ViewPicker& picker, McpCalls& calls);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult place(const retroeng::JsonItem& a);
    retroeng::editor::McpResult remove(const retroeng::JsonItem& a);
    retroeng::editor::McpResult duplicate(const retroeng::JsonItem& a);
    retroeng::editor::McpResult move(const retroeng::JsonItem& a);
    retroeng::editor::McpResult drop(const retroeng::JsonItem& a);
    retroeng::editor::McpResult select(const retroeng::JsonItem& a);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    MissionOpener& opener_;
    ViewPicker& picker_;
    McpCalls& calls_;
};

}  // namespace skynet::editor
