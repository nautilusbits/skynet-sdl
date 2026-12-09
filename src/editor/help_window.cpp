#include "editor/help_window.h"

#include <algorithm>
#include <cstddef>

#include <imgui.h>

#include "editor/editor_keys.h"

namespace skynet::editor {

void HelpWindow::open() {
    shown_ = true;
    subject_.reset();
    turned_ = true;
}

void HelpWindow::open(const HelpSubject& subject) {
    shown_ = true;
    subject_ = subject;
    turned_ = true;
}

void HelpWindow::draw() {
    if (!shown_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(640.0f, 420.0f), ImGuiCond_FirstUseEver);
    if (turned_) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("Help###help", &shown_)) {
        if (turned_) {
            ImGui::SetScrollY(0.0f);
            turned_ = false;
        }

        if (!subject_) {
            keys_page();
        } else if (subject_->item != nullptr) {
            item_page(*subject_);
        } else {
            panel_page(subject_->panel);
        }
    }
    ImGui::End();
}

void HelpWindow::item_page(const HelpSubject& subject) {
    const ItemHelp& item = *subject.item;
    ImGui::TextDisabled("%s", help_texts::panel(subject.panel).title);
    ImGui::SeparatorText(item.label);
    ImGui::TextWrapped("%s", item.tip);
    technical(item);

    ImGui::Spacing();
    if (ImGui::Button("This panel")) {
        open(HelpSubject{subject.panel, nullptr});
    }
    ImGui::SameLine();
    if (ImGui::Button("All keys")) {
        open();
    }
}

void HelpWindow::panel_page(HelpPanel panel) {
    const PanelHelp& help = help_texts::panel(panel);
    ImGui::SeparatorText(help.title);
    ImGui::TextWrapped("%s", help.about);
    if (ImGui::Button("All keys")) {
        open();
    }

    // Every item of the panel: its label, what it does, its DOS meaning.
    for (std::size_t i = 0; i < help.count; ++i) {
        const ItemHelp& item = help.items[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Spacing();
        ImGui::TextUnformatted(item.label);
        ImGui::Indent();
        ImGui::TextWrapped("%s", item.tip);
        technical(item);
        ImGui::Unindent();
        ImGui::PopID();
    }
}

void HelpWindow::keys_page() {
    ImGui::TextWrapped(
        "F1 over a button, box or row shows its help; over a panel, the "
        "panel's.");
    ImGui::Separator();

    // editor_keys' rows, as --help lists them: the keys in a column as wide
    // as the widest, then what they do; a row without keys is a heading.
    const editor_keys::Row* all = editor_keys::rows();
    const std::size_t count = editor_keys::row_count();
    float column = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        column = std::max(column, ImGui::CalcTextSize(all[i].keys).x);
    }
    column += ImGui::GetStyle().ItemSpacing.x * 3.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const editor_keys::Row& row = all[i];
        if (row.keys[0] == '\0') {
            ImGui::TextDisabled("%s", row.what);
            continue;
        }

        ImGui::TextUnformatted(row.keys);
        ImGui::SameLine(column);
        ImGui::TextWrapped("%s", row.what);
    }
}

void HelpWindow::technical(const ItemHelp& item) {
    if (item.tech[0] == '\0') {
        return;
    }

    // Collapsed: the designer's words first, the DOS record on request.
    if (ImGui::TreeNode("Technical")) {
        ImGui::TextWrapped("%s", item.tech);
        ImGui::TextDisabled("Editor name: %s", item.id);
        ImGui::TreePop();
    }
}

}  // namespace skynet::editor
