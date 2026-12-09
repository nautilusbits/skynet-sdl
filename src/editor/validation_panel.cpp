#include "editor/validation_panel.h"

#include <cstddef>
#include <string>

#include <imgui.h>

#include "retroeng/core/math.h"
#include "editor/editor_layout.h"
#include "editor/editor_panels.h"
#include "editor/help_tips.h"

namespace skynet::editor {

ValidationPanel::ValidationPanel(EditorSession& session, ShownLevel& shown,
                                 Selection& selection, MissionOpener& opener,
                                 EditorLayout& layout)
    : list_(session, shown, selection, opener), layout_(layout) {}

void ValidationPanel::draw(const retroeng::Vec2& at,
                           const retroeng::Vec2& size) {
    layout_.panel_at(at, size);
    if (!layout_.begin_panel(EditorPanel::Validation)) {
        ImGui::End();
        return;
    }
    help_tips::window(HelpPanel::Validation);

    list_.refresh();
    if (!list_.open()) {
        ImGui::TextDisabled("Open a mission to validate it.");
    } else {
        rows();
    }
    ImGui::End();
}

void ValidationPanel::rows() {
    ImGui::TextUnformatted(list_.summary().c_str());
    ImGui::Separator();
    if (!ImGui::BeginChild("rows")) {
        ImGui::EndChild();
        return;
    }

    const std::vector<ValidationRow>& rows = list_.rows();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const ValidationRow& row = rows[i];
        ImVec4 colour(0.6f, 0.8f, 1.0f, 1.0f);
        if (row.level == ValidationLevel::Error) {
            colour = ImVec4(1.0f, 0.4f, 0.35f, 1.0f);
        } else if (row.level == ValidationLevel::Warning) {
            colour = ImVec4(1.0f, 0.8f, 0.3f, 1.0f);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        const std::string label =
            ValidationList::label(row) + "##v" + std::to_string(i);
        if (ImGui::Selectable(label.c_str(), list_.selected(row))) {
            list_.pick(row);
        }
        help_tips::item(HelpPanel::Validation, "row");
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
}

}  // namespace skynet::editor
