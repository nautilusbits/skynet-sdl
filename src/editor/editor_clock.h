#pragma once

// The editor's wall clock.

#include <cstdint>

namespace skynet::editor {

/// Nanoseconds since the program started.
std::int64_t now_ns();

}  // namespace skynet::editor
