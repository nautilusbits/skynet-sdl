#include "editor/mods_window.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <utility>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/mod_order.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/mod_rules.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/prefs_file.h"
#include "editor/save_slot.h"
#include "editor/unsaved_prompt.h"
#include "storage/user_folder.h"

namespace skynet::editor {

namespace {

bool same_name(const std::string& left, const std::string& right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a)) ==
                                 std::tolower(static_cast<unsigned char>(b));
                      });
}

}  // namespace

ModsWindow::ModsWindow(const EditorOptions& options, EditorSession& session,
                       EditorPrefs& prefs, PrefsFile& prefs_file,
                       SaveSlot& save_slot, UnsavedPrompt& prompt)
    : options_(options),
      session_(session),
      prefs_(prefs),
      prefs_file_(prefs_file),
      save_slot_(save_slot),
      prompt_(prompt) {}

void ModsWindow::open() {
    catalog_ = mods::scan_mods(save_slot_.mods_dir(), save_slot_.system_mods());
    std::optional<std::vector<std::string>> command_line;
    if (options_.mod) {
        command_line = retroeng::ModOrder::parse(*options_.mod);
    }
    mod_edit_ = retroeng::ModOrder::effective(prefs_.mods, command_line,
                                              save_slot_.system_mods());
    show_mods_ = true;
}

void ModsWindow::draw() {
    if (!show_mods_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(480.0f, 400.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Mods", &show_mods_)) {
        ImGui::TextWrapped("Folder: %s", save_slot_.mods_dir().c_str());
        ImGui::Separator();
        ImGui::TextUnformatted("Available (tick to enable):");
        bool any_user = false;
        for (const retroeng::ModEntry& mod : catalog_) {
            if (mod.kind == retroeng::ModKind::System) {
                continue;
            }
            any_user = true;
            bool on = false;
            for (const std::string& name : mod_edit_) {
                if (same_name(name, mod.name)) {
                    on = true;
                    break;
                }
            }

            ImGui::BeginDisabled(mod.problem.has_value());
            if (ImGui::Checkbox((mod.title() + "##" + mod.name).c_str(), &on)) {
                if (on) {
                    retroeng::ModOrder::enable(mod_edit_, mod.name, catalog_);
                } else {
                    retroeng::ModOrder::disable(mod_edit_, mod.name);
                }
            }
            ImGui::EndDisabled();

            if (mod.problem || (mod.manifest && mod.manifest->description)) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", mod.problem
                                              ? mod.problem->c_str()
                                              : mod.manifest->description->c_str());
            }
        }

        if (!any_user) {
            ImGui::TextDisabled("no mods in the folder");
        }

        ImGui::Separator();
        ImGui::TextUnformatted("Load order (later wins):");
        for (std::size_t i = 0; i < mod_edit_.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::ArrowButton("up", ImGuiDir_Up) && i > 0) {
                std::swap(mod_edit_[i - 1], mod_edit_[i]);
            }

            ImGui::SameLine();
            if (ImGui::ArrowButton("down", ImGuiDir_Down) &&
                i + 1 < mod_edit_.size()) {
                std::swap(mod_edit_[i + 1], mod_edit_[i]);
            }

            ImGui::SameLine();
            ImGui::TextUnformatted(
                (std::to_string(i + 1) + ". " + mod_edit_[i]).c_str());
            ImGui::PopID();
        }

        ImGui::Separator();
        if (ImGui::Button("Apply and reload")) {
            prefs_.mods = mod_edit_;
            prefs_file_.mark();
            mods::ModContent::mount(
                save_slot_.mods_dir(),
                retroeng::ModOrder::effective(mod_edit_, std::nullopt,
                                              save_slot_.system_mods()));
            if (mod_edit_.empty()) {
                retroeng::Log::info("Edit", "No mods");
            } else {
                std::string list;
                for (const std::string& name : mod_edit_) {
                    if (!list.empty()) {
                        list += ", ";
                    }
                    list += name;
                }
                retroeng::Log::info("Edit", "Mods: " + list);
            }
            show_mods_ = false;
            if (session_.world() != nullptr) {
                prompt_.request_open(session_.current());
            }
        }
    }
    ImGui::End();
}

}  // namespace skynet::editor
