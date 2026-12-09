#pragma once

// The MCP tools of the terrain (SculptBrush, the terrain actions), each edit
// one undo step.

#include "retroeng/editor/mcp_result.h"

namespace retroeng {
class JsonItem;
}

namespace skynet::editor {

class LevelTerrain;
class McpCalls;
class McpRegistrar;
class ShownLevel;
class TerrainModel;
class TerrainTools;

class McpTerrainTools {
public:
    McpTerrainTools(ShownLevel& shown, LevelTerrain& terrain,
                    TerrainTools& terrain_tools, McpCalls& calls);

    /// The topic's tools added to a server.
    void add_to(McpRegistrar& to);

private:
    retroeng::editor::McpResult brush(const retroeng::JsonItem& a);
    retroeng::editor::McpResult generate(const retroeng::JsonItem& a);
    /// The terrain of the instance a call names, shown.
    TerrainModel& terrain_model(const retroeng::JsonItem& a);

    ShownLevel& shown_;
    LevelTerrain& terrain_;
    TerrainTools& terrain_tools_;
    McpCalls& calls_;
};

}  // namespace skynet::editor
