#pragma once

// The shipped table files (assets/tables/<name>.json), compiled into the binary
// by cmake/embed_tables.cmake. Internal to skynet_data: GameTables is the public
// way to them.

#include <string_view>

namespace skynet::data {

/// The bytes of a shipped table file; empty when the file is not embedded.
std::string_view embedded_table_text(std::string_view name);

}  // namespace skynet::data
