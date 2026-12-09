#pragma once

// The MCP screenshot tool's calls waiting: answered with the view target's
// picture after the next present that draws it.

#include <future>
#include <vector>

#include "retroeng/editor/mcp_result.h"

namespace skynet::editor {

class Viewport;

class McpShots {
public:
    explicit McpShots(Viewport& viewport) : viewport_(viewport) {}

    /// A shot of the next frame.
    std::future<retroeng::editor::McpResult> ask();

    /// The calls waiting answered with the frame just presented.
    void take();

    /// The calls waiting let go unanswered (the editor ends).
    void drop() { waiting_.clear(); }

private:
    Viewport& viewport_;
    std::vector<std::promise<retroeng::editor::McpResult>> waiting_;
};

}  // namespace skynet::editor
