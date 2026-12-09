#include "editor/mcp_shots.h"

#include "editor/viewport.h"

namespace skynet::editor {

using retroeng::editor::McpResult;

std::future<McpResult> McpShots::ask() {
    waiting_.emplace_back();
    return waiting_.back().get_future();
}

void McpShots::take() {
    if (waiting_.empty()) {
        return;
    }

    // One picture, from the view target's just presented frame, for every
    // call waiting.
    ViewPicture picture;
    if (viewport_.shown()) {
        picture = viewport_.capture();
    }

    for (std::promise<McpResult>& shot : waiting_) {
        try {
            if (!picture.rgba.empty()) {
                shot.set_value(McpResult::image(picture.width, picture.height,
                                                picture.rgba));
            } else {
                shot.set_value(McpResult::error(
                    "The Viewport is not shown (closed in a tab or collapsed)"));
            }
        } catch (...) {
            // The agent's request is already gone.
        }
    }
    waiting_.clear();
}

}  // namespace skynet::editor
