#include "editor/save_as_window.h"

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <system_error>

#include <imgui.h>

#include "editor/editor_window.h"
#include "editor/mission_save.h"
#include "editor/save_slot.h"
#include "editor/save_target.h"

namespace skynet::editor {

namespace {

constexpr const char* save_as_popup = "Save As Mod";

std::string trim(std::string text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

SaveAsWindow::SaveAsWindow(EditorWindow& window, SaveSlot& save_slot,
                           MissionSave& save)
    : window_(window), save_slot_(save_slot), save_(save) {}

void SaveAsWindow::ask() {
    save_as_name_ = save_slot_.name().value_or("");
    save_as_error_.clear();
    show_save_as_ = true;
}

void SaveAsWindow::draw() {
    if (show_save_as_) {
        ImGui::OpenPopup(save_as_popup);
        show_save_as_ = false;
    }

    if (!ImGui::BeginPopupModal(save_as_popup, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextUnformatted(("The folder mod the mission's layers go to, in " +
                            save_slot_.mods_dir() + ":")
                               .c_str());
    char name[129];
    std::snprintf(name, sizeof(name), "%s", save_as_name_.c_str());
    const bool enter = ImGui::InputText("Mod name", name, sizeof(name),
                                        ImGuiInputTextFlags_EnterReturnsTrue);
    save_as_name_ = name;
    ImGui::SameLine();
    if (ImGui::Button("Browse...##saveAs")) {
        const std::string wanted = trim(save_as_name_);
        const std::filesystem::path folder =
            std::filesystem::path(save_slot_.mods_dir()) / wanted;
        std::error_code code;
        const std::optional<std::string> start =
            !wanted.empty() && std::filesystem::is_directory(folder, code)
                ? std::optional<std::string>(folder.string())
                : std::optional<std::string>(save_slot_.mods_dir());
        window_.dialogs().open_folder(
            window_.window(), start,
            [this](std::optional<std::string> picked) {
                if (!picked) {
                    return;
                }
                std::string error;
                const std::optional<std::string> chosen = SaveTarget::browsed(
                    save_slot_.mods_dir(), *picked, save_as_name_,
                    save_slot_.system_mods(), error);
                save_as_error_ = error;
                if (chosen) {
                    save_as_name_ = *chosen;
                }
            },
            "Save as mod: the mods folder or a folder mod in it");
    }

    if (!save_as_error_.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s",
                           save_as_error_.c_str());
    }

    if (ImGui::Button("Save") || enter) {
        std::string error;
        const std::optional<std::string> folder =
            save_slot_.folder_of(save_as_name_, error);
        // Folder() answers with the reason, or with none once it is happy.
        save_as_error_ = error;
        if (folder && save_.save_to(save_as_name_, true)) {
            ImGui::CloseCurrentPopup();
        } else if (save_as_error_.empty()) {
            save_as_error_ = "Not saved: see the log.";
        }
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

}  // namespace skynet::editor
