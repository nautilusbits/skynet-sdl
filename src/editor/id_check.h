#pragma once

// --check-ids: every item ImGui adds is recorded as (window, ID) per frame; an
// ID added twice to one window in a frame is a conflict (two widgets sharing
// hover, clicks and state, e.g. Terrain's tool "Turn" and a combo "Turn").

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "editor/imgui_item_hooks.h"

namespace skynet::editor {

class IdCheck final : public ItemSink {
public:
    IdCheck() = default;
    ~IdCheck() override;

    IdCheck(const IdCheck&) = delete;
    IdCheck& operator=(const IdCheck&) = delete;

    /// False when this build's ImGui has no item hooks.
    static bool available();

    /// Records the items of the current ImGui context from its next frame.
    void start();
    void stop();

    /// The conflicts seen, one line each: "window: label (ID 0x...)".
    std::vector<std::string> conflicts() const;

    void added(ImGuiID window, const char* window_name, ImGuiID id, int frame,
               bool allowed) override;
    void named(ImGuiID window, ImGuiID id, const char* label) override;

private:
    struct Conflict {
        std::string window;
        ImGuiID window_id = 0;
        ImGuiID id = 0;
    };

    static std::uint64_t pair(ImGuiID window, ImGuiID id);

    bool started_ = false;
    int frame_ = -1;
    /// This frame's items.
    std::unordered_map<std::uint64_t, int> seen_;
    /// The labels items gave, for the report.
    std::unordered_map<std::uint64_t, std::string> labels_;
    std::map<std::uint64_t, Conflict> conflicts_;
};

}  // namespace skynet::editor
