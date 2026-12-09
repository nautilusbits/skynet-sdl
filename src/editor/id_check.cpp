#include "editor/id_check.h"

#include <cstdio>

#include <imgui_internal.h>

namespace skynet::editor {

IdCheck::~IdCheck() { stop(); }

bool IdCheck::available() {
#ifdef SKYNET_IMGUI_ITEM_HOOKS
    return true;
#else
    return false;
#endif
}

void IdCheck::start() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (ctx == nullptr) {
        return;
    }

    ctx->TestEngine = this;
    ctx->TestEngineHookItems = true;
    started_ = true;
}

void IdCheck::stop() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!started_ || ctx == nullptr || ctx->TestEngine != this) {
        return;
    }

    ctx->TestEngine = nullptr;
    ctx->TestEngineHookItems = false;
    started_ = false;
}

std::uint64_t IdCheck::pair(ImGuiID window, ImGuiID id) {
    return (static_cast<std::uint64_t>(window) << 32) | id;
}

void IdCheck::added(ImGuiID window, const char* window_name, ImGuiID id,
                    int frame, bool allowed) {
    // A new frame starts a new item list.
    if (frame != frame_) {
        frame_ = frame;
        seen_.clear();
    }

    const std::uint64_t key = pair(window, id);
    if (++seen_[key] < 2 || allowed) {
        return;
    }

    conflicts_.emplace(key, Conflict{window_name, window, id});
}

void IdCheck::named(ImGuiID window, ImGuiID id, const char* label) {
    labels_[pair(window, id)] = label;
}

std::vector<std::string> IdCheck::conflicts() const {
    std::vector<std::string> lines;
    for (const auto& [key, conflict] : conflicts_) {
        const auto label = labels_.find(key);
        char id[16];
        std::snprintf(id, sizeof id, "0x%08X", conflict.id);
        lines.push_back(conflict.window + ": \"" +
                        (label != labels_.end() ? label->second : "?") +
                        "\" (ID " + id + ")");
    }
    return lines;
}

}  // namespace skynet::editor
