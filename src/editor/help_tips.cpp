#include "editor/help_tips.h"

#include <imgui.h>

namespace skynet::editor::help_tips {

namespace {

/// What the pointer is over: an item beats its window, which beats the panel
/// with the keyboard. Kept per frame: F1 reads the last finished frame's.
struct Hover {
    int frame = -1;
    std::optional<HelpSubject> item;
    std::optional<HelpSubject> window;
    std::optional<HelpSubject> focused;
};

Hover current;
Hover last;

/// Starts a new frame's record when ImGui's frame moved on.
Hover& now() {
    const int frame = ImGui::GetFrameCount();
    if (current.frame != frame) {
        last = current;
        current = Hover{frame, std::nullopt, std::nullopt, std::nullopt};
    }
    return current;
}

}  // namespace

const ItemHelp* find(HelpPanel panel, const std::string& section,
                     const std::string& id) {
    if (const ItemHelp* own = help_texts::find(panel, section + "/" + id)) {
        return own;
    }
    return help_texts::find(panel, id);
}

void item(HelpPanel panel, const std::string& id) {
    item(panel, help_texts::find(panel, id));
}

void item(HelpPanel panel, const ItemHelp* help) {
    if (help == nullptr || !ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        return;
    }

    now().item = HelpSubject{panel, help};
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip |
                             ImGuiHoveredFlags_AllowWhenDisabled)) {
        // F1 adds only the Technical part: say so only when there is one.
        ImGui::SetTooltip(help->tech[0] != '\0' ? "%s\n(F1: more)" : "%s",
                          help->tip);
    }
}

void window(HelpPanel panel) {
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) {
        now().window = HelpSubject{panel, nullptr};
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        now().focused = HelpSubject{panel, nullptr};
    }
}

std::optional<HelpSubject> hovered() {
    // The frame before this one; an older record is a pointer gone since.
    const int frame = ImGui::GetFrameCount();
    const Hover& done = current.frame == frame ? last : current;
    if (done.frame != frame - 1) {
        return std::nullopt;
    }
    if (done.item) {
        return done.item;
    }
    return done.window ? done.window : done.focused;
}

}  // namespace skynet::editor::help_tips
