#pragma once

// Entities as the MCP tools find and answer them.

#include "retroeng/core/json.h"
#include "formats/map_file.h"

namespace skynet::editor {

/// The map's entity `key`; throws when there is none.
const formats::MapEntity& entity_or_throw(const formats::MapFile& map, int key);

/// Its key, kind, label, position and trigger.
retroeng::JsonItem entity_json(const formats::MapFile& map,
                               const formats::MapEntity& entity);

}  // namespace skynet::editor
