// Dear ImGui's test-engine hooks, compiled into the imgui target: they hand
// each item to the ItemSink in ImGuiContext::TestEngine (editor/id_check.h).

#include "editor/imgui_item_hooks.h"

#include <imgui_internal.h>

namespace {

skynet::editor::ItemSink* sink_of(ImGuiContext* ctx) {
    return ctx != nullptr && ctx->CurrentWindow != nullptr
               ? static_cast<skynet::editor::ItemSink*>(ctx->TestEngine)
               : nullptr;
}

}  // namespace

void ImGuiTestEngineHook_ItemAdd(ImGuiContext* ctx, ImGuiID id,
                                 const ImRect& /*bb*/,
                                 const ImGuiLastItemData* item_data) {
    skynet::editor::ItemSink* sink = sink_of(ctx);
    if (sink == nullptr || id == 0) {
        return;
    }

    const bool allowed =
        item_data != nullptr &&
        (item_data->ItemFlags & ImGuiItemFlags_AllowDuplicateId) != 0;
    const ImGuiWindow* window = ctx->CurrentWindow;
    sink->added(window->ID, window->Name, id, ctx->FrameCount, allowed);
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext* ctx, ImGuiID id,
                                  const char* label,
                                  ImGuiItemStatusFlags /*flags*/) {
    skynet::editor::ItemSink* sink = sink_of(ctx);
    if (sink == nullptr || id == 0 || label == nullptr) {
        return;
    }

    sink->named(ctx->CurrentWindow->ID, id, label);
}

void ImGuiTestEngineHook_Log(ImGuiContext* /*ctx*/, const char* /*fmt*/, ...) {}

const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext* /*ctx*/,
                                               ImGuiID /*id*/) {
    return nullptr;
}
