// The Trigger graph window's add-node menu and side panel.

#include "editor/trigger_graph_window.h"

#include <cstdio>
#include <cstring>
#include <map>

#include <imgui.h>

#include "editor/graph_layout.h"
#include "editor/help_tips.h"

namespace skynet::editor {

namespace {

using retroeng::Vec4;

const Vec4 error{1.0f, 0.25f, 0.25f, 1.0f};
const Vec4 warning{1.0f, 0.65f, 0.15f, 1.0f};
const Vec4 pass{0.35f, 0.9f, 0.4f, 1.0f};

ImVec4 im(const Vec4& c) {
    return ImVec4{c.x, c.y, c.z, c.w};
}

/// Ordinal, ASCII-case-insensitive: the filter boxes' match.
bool contains_ci(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    const auto lower = [](char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    };
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool same = true;
        for (std::size_t k = 0; k < needle.size(); ++k) {
            if (lower(haystack[i + k]) != lower(needle[k])) {
                same = false;
                break;
            }
        }
        if (same) {
            return true;
        }
    }
    return false;
}

// SetTooltip formats printf-style: the tip is passed as a value, not a format.
void tooltip(const std::string& tip) {
    ImGui::SetTooltip("%s", tip.c_str());
}

}  // namespace

// ---- the add-node menu ----

// Right-click on empty canvas: the node kinds by category, a search box first.
void TriggerGraphWindow::add_menu(GraphView& view) {
    if (!ImGui::BeginPopup(add_popup)) {
        return;
    }

    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }

    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s", add_filter_.c_str());
    if (ImGui::InputTextWithHint("##addFilter", "search", buffer,
                                 sizeof(buffer))) {
        add_filter_ = buffer;
    }

    std::string category;
    bool have_category = false;
    for (const CanvasNodeKind& kind : view.kinds()) {
        if (!add_filter_.empty() && !contains_ci(kind.label, add_filter_) &&
            !contains_ci(kind.category, add_filter_)) {
            continue;
        }

        if (!have_category || kind.category != category) {
            category = kind.category;
            have_category = true;
            ImGui::SeparatorText(category.c_str());
        }

        ImGui::PushID(kind.id.c_str());
        if (ImGui::Selectable(kind.label.c_str())) {
            add(view, kind);
        }
        ImGui::PopID();
        help_tips::item(HelpPanel::Graph, "add");
    }

    ImGui::EndPopup();
}

void TriggerGraphWindow::add(GraphView& view, const CanvasNodeKind& kind) {
    if (const std::optional<int> id = view.add(kind.id, add_at_)) {
        canvas_.select(*id);
        log_("Trigger graph: added " + kind.label);
        return;
    }

    log_("Trigger graph: " + kind.label + " not added");
}

// ---- the side panel ----

void TriggerGraphWindow::side(GraphView& view) {
    if (!ImGui::BeginChild("##graphSide", ImVec2{0.0f, 0.0f},
                           ImGuiChildFlags_Borders)) {
        ImGui::EndChild();
        return;
    }

    issues(view);
    verified(view);
    ImGui::EndChild();
}

// Each issue: click to select and pan to its node.
void TriggerGraphWindow::issues(GraphView& view) {
    const std::vector<CanvasIssue>& list = view.issues();
    const std::string header =
        "Issues (" + std::to_string(list.size()) + ")###issues";
    if (!ImGui::CollapsingHeader(header.c_str(),
                                 ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }

    const std::map<int, const CanvasNode*> titles =
        GraphLayout::by_id(view.nodes());
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        const CanvasIssue& issue = list[static_cast<std::size_t>(i)];
        const auto found = titles.find(issue.node);
        const std::string node_title = found != titles.end()
                                           ? found->second->title
                                           : std::to_string(issue.node);
        ImGui::PushStyleColor(
            ImGuiCol_Text,
            im(issue.level == IssueLevel::Error ? error : warning));
        const std::string label =
            node_title + ": " + issue.text + "##issue" + std::to_string(i);
        if (ImGui::Selectable(label.c_str())) {
            canvas_.focus(view, issue.node);
        }
        ImGui::PopStyleColor();
    }
}

// The last Verify per chain: green PASS, red FAIL; click to select the chain's
// nodes.
void TriggerGraphWindow::verified(GraphView& view) {
    if (!ImGui::CollapsingHeader("Verify###verify",
                                 ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }

    if (!results_) {
        ImGui::TextDisabled("Not run (Verify).");
        return;
    }

    for (int i = 0; i < static_cast<int>(results_->size()); ++i) {
        const CanvasChain& chain = (*results_)[static_cast<std::size_t>(i)];
        ImGui::PushStyleColor(ImGuiCol_Text, im(chain.passed ? pass : error));
        const std::string label =
            std::string(chain.passed ? "PASS " : "FAIL ") + chain.name +
            "##chain" + std::to_string(i);
        if (ImGui::Selectable(label.c_str())) {
            canvas_.show(view, chain.nodes);
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered() && !chain.text.empty()) {
            tooltip(chain.text);
        }

        problems(view, chain, i);
    }
}

// A failed chain's problems, one row per node: click to select and pan to it.
void TriggerGraphWindow::problems(GraphView& view, const CanvasChain& chain,
                                  int index) {
    if (chain.problems.empty()) {
        return;
    }

    const std::map<int, const CanvasNode*> titles =
        GraphLayout::by_id(view.nodes());
    ImGui::Indent();
    for (int i = 0; i < static_cast<int>(chain.problems.size()); ++i) {
        const CanvasIssue& problem =
            chain.problems[static_cast<std::size_t>(i)];
        const auto found = titles.find(problem.node);
        const std::string node_title = found != titles.end()
                                           ? found->second->title
                                           : std::to_string(problem.node);
        ImGui::PushStyleColor(
            ImGuiCol_Text,
            im(problem.level == IssueLevel::Error ? error : warning));
        const std::string label = node_title + ": " + problem.text +
                                  "##problem" + std::to_string(index) + "." +
                                  std::to_string(i);
        if (ImGui::Selectable(label.c_str())) {
            canvas_.focus(view, problem.node);
        }
        ImGui::PopStyleColor();
    }

    ImGui::Unindent();
}

}  // namespace skynet::editor
