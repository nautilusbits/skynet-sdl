#pragma once

// Port of SkyNet.Edit/EditorKeys.cs: Help > Keys (F1) and the Keys part of
// --help. One row per key, as the handlers take them (Shortcuts, PlaceKeys,
// ClipboardKeys, PlayKeys, TerrainKeys, GizmoKeys, Fly, the trigger graph
// canvas, the viewers).

#include <cstddef>
#include <string>

namespace skynet::editor::editor_keys {

/// One row: its keys and what they do. No keys: a heading (no text either: a
/// blank line).
struct Row {
    const char* keys;
    const char* what;
};

/// Every row, in their order.
const Row* rows();
std::size_t row_count();

/// The rows as text: key column, then what it does; a row without keys is a
/// heading.
std::string text();

}  // namespace skynet::editor::editor_keys
