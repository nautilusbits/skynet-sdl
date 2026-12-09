#pragma once

// The MCP tools that find entities and read and set their Details rows, each
// edit one undo step. Positions: an entity's x, y, z are its DOS record's (the
// Details panel's); "world" is where it stands in the view (x east, y up, z =
// -DOS z).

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

class EditorAssets;
class EditorSession;
class McpCalls;
class McpRegistrar;
class ShownLevel;

class McpEntityTools {
public:
    McpEntityTools(EditorSession& session, ShownLevel& shown,
                   EditorAssets& assets, McpCalls& calls);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult query(const retroeng::JsonItem& a);
    retroeng::editor::McpResult get(const retroeng::JsonItem& a);
    retroeng::editor::McpResult set(const retroeng::JsonItem& a);
    /// The Details panel's sections of entities, with the robot types the
    /// Tables grid has.
    std::vector<DetailSection> details_of(
        const formats::MapFile& map,
        const std::vector<formats::MapEntity>& list);

    EditorSession& session_;
    ShownLevel& shown_;
    EditorAssets& assets_;
    McpCalls& calls_;
};

}  // namespace skynet::editor
