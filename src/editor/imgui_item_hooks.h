#pragma once

// Dear ImGui's test-engine hooks (IMGUI_ENABLE_TEST_ENGINE, set on the imgui
// target by src/editor/CMakeLists.txt). Each item ImGui adds goes to the sink
// in the context's TestEngine slot; with the slot empty nothing happens.
//
//   ItemAdd(id)   -> ItemSink::added(window, id)
//   ItemInfo(id)  -> ItemSink::named(window, id, label)

#include <imgui.h>

namespace skynet::editor {

class ItemSink {
public:
    virtual ~ItemSink() = default;

    /// Item `id` (not 0) added to `window` (ImGui's name for it) in `frame`;
    /// `allowed` when the item asked for its ID twice
    /// (ImGuiItemFlags_AllowDuplicateId).
    virtual void added(ImGuiID window, const char* window_name, ImGuiID id,
                       int frame, bool allowed) = 0;

    /// The label of item `id` of `window`.
    virtual void named(ImGuiID window, ImGuiID id, const char* label) = 0;
};

}  // namespace skynet::editor
