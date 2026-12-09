#include "editor/detail_widgets.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include <imgui.h>

namespace skynet::editor {

namespace {

/// A combo gets a filter box from this many choices.
constexpr int filter_from = 12;

bool contains_ignore_case(const std::string& text, const std::string& part) {
    if (part.empty()) {
        return true;
    }
    const auto lower = [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    };
    std::string haystack = text;
    std::string needle = part;
    std::transform(haystack.begin(), haystack.end(), haystack.begin(), lower);
    std::transform(needle.begin(), needle.end(), needle.begin(), lower);
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

std::optional<int> DetailWidgets::combo(
    const std::string& preview, const std::vector<DetailChoice>& choices,
    std::optional<int> current) {
    if (!ImGui::BeginCombo("##c", preview.c_str(),
                           ImGuiComboFlags_HeightLarge)) {
        return std::nullopt;
    }

    if (ImGui::IsWindowAppearing()) {
        filter_.clear();
        if (static_cast<int>(choices.size()) >= filter_from) {
            ImGui::SetKeyboardFocusHere();
        }
    }

    if (static_cast<int>(choices.size()) >= filter_from) {
        char typed[64];
        std::snprintf(typed, sizeof typed, "%s", filter_.c_str());
        if (ImGui::InputTextWithHint("##filter", "filter", typed,
                                     sizeof typed)) {
            filter_ = typed;
        }
    }

    std::optional<int> picked;
    for (const DetailChoice& choice : choices) {
        if (!filter_.empty() && !contains_ignore_case(choice.label, filter_)) {
            continue;
        }

        // Two choices may share a label: each its own ID.
        const bool selected = current && choice.value == *current;
        ImGui::PushID(choice.value);
        if (ImGui::Selectable(choice.label.c_str(), selected) &&
            (!current || choice.value != *current)) {
            picked = choice.value;
        }
        ImGui::PopID();
    }

    ImGui::EndCombo();
    return picked;
}

}  // namespace skynet::editor
