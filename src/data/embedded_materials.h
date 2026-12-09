#pragma once

// The shipped enhanced-look material tables (assets/materials/<name>.json),
// compiled into the binary by cmake/embed_materials.cmake. Internal to
// skynet_data: GameTables::material_bytes is the public way to them.

#include <string_view>

namespace skynet::data {

/// The bytes of a shipped material table; empty when it is not embedded.
std::string_view embedded_material_text(std::string_view name);

}  // namespace skynet::data
