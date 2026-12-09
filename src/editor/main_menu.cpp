#include "editor/main_menu.h"

#include <optional>
#include <vector>

#include <imgui.h>

#include "retroeng/editor/undo_stack.h"
#include "editor/about_window.h"
#include "editor/autosave.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/help_tips.h"
#include "editor/help_window.h"
#include "editor/mission_browser.h"
#include "editor/mission_save.h"
#include "editor/mods_window.h"
#include "editor/new_map_windows.h"
#include "editor/play_menu.h"
#include "editor/preferences_window.h"
#include "editor/prefs_sync.h"
#include "editor/save_as_window.h"
#include "editor/save_slot.h"
#include "editor/selection.h"
#include "editor/selection_edits.h"
#include "editor/shortcuts.h"
#include "editor/terrain_tools.h"
#include "editor/transform_tool.h"
#include "editor/unsaved_prompt.h"
#include "editor/view_menu.h"
#include "formats/game_data.h"
#include "formats/map_file.h"

namespace skynet::editor {

MainMenu::MainMenu(const MainMenuParts& parts) : parts_(parts) {}

float MainMenu::draw() {
    // --open-menu names the menu the forced click opens (once).
    if (force_step_ == 0 && force_menu_.empty() && parts_.options.open_menu &&
        !parts_.options.open_menu->empty()) {
        force_menu_ = *parts_.options.open_menu;
    }

    if (!ImGui::BeginMainMenuBar()) {
        return 0.0f;
    }

    if (menu("File")) {
        if (ImGui::MenuItem("Open Mission...", "Ctrl+O")) {
            parts_.missions.open_missions();
        }

        if (ImGui::MenuItem(
                help_texts::label(HelpPanel::Menus, "Open Arena..."), "", false,
                parts_.session.data_of(formats::GameKind::SkyNet) != nullptr)) {
            parts_.missions.open_arenas();
        }
        help_tips::item(HelpPanel::Menus, "Open Arena...");

        if (ImGui::MenuItem(help_texts::label(HelpPanel::Menus, "New Map..."),
                            "", false,
                            parts_.session.world() != nullptr &&
                                !parts_.session.arena_open())) {
            parts_.new_maps.ask_map();
        }
        help_tips::item(HelpPanel::Menus, "New Map...");
        if (ImGui::MenuItem("New Mission...")) {
            parts_.new_maps.ask_mission();
        }

        const std::vector<int> recent = parts_.prefs.recent;
        if (ImGui::BeginMenu("Recent missions", !recent.empty())) {
            for (int number : recent) {
                if (ImGui::MenuItem(
                        parts_.missions
                            .mission_label(formats::GameKind::SkyNet, number)
                            .c_str())) {
                    parts_.prompt.request_open(
                        OpenTarget{formats::GameKind::SkyNet, number, false});
                }
            }
            ImGui::EndMenu();
        }

        if (ImGui::MenuItem("Mods...")) {
            parts_.mods_window.open();
        }
        help_tips::item(HelpPanel::Menus, "Mods...");

        ImGui::Separator();
        const std::string save_label =
            parts_.save_slot.name() ? "Save to " + *parts_.save_slot.name()
                                    : std::string("Save");
        if (ImGui::MenuItem(save_label.c_str(), "Ctrl+S", false,
                            parts_.session.doc() != nullptr ||
                                parts_.save.unsaved_tables())) {
            parts_.save.save();
        }
        help_tips::item(HelpPanel::Menus, "Save");

        if (ImGui::MenuItem(
                help_texts::label(HelpPanel::Menus, "Save As Mod..."), "",
                false, parts_.session.doc() != nullptr)) {
            parts_.save_as.ask();
        }
        help_tips::item(HelpPanel::Menus, "Save As Mod...");

        if (ImGui::MenuItem(
                help_texts::label(HelpPanel::Menus, "Restore Autosave..."), "",
                false, parts_.session.doc() != nullptr)) {
            parts_.autosave.open_list();
        }
        help_tips::item(HelpPanel::Menus, "Restore Autosave...");

        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Alt+F4")) {
            parts_.prompt.request_exit();
        }

        ImGui::EndMenu();
    }

    if (menu("Edit")) {
        retroeng::editor::UndoStack* history = &parts_.session.history();
        const std::optional<std::string> undo_label =
            history != nullptr ? history->undo_label() : std::nullopt;
        const std::optional<std::string> redo_label =
            history != nullptr ? history->redo_label() : std::nullopt;
        const std::string undo =
            undo_label ? "Undo " + *undo_label : std::string("Undo");
        const std::string redo =
            redo_label ? "Redo " + *redo_label : std::string("Redo");
        if (ImGui::MenuItem(undo.c_str(), "Ctrl+Z", false,
                            history != nullptr && history->can_undo())) {
            history->undo();
        }
        if (ImGui::MenuItem(redo.c_str(), "Ctrl+Y", false,
                            history != nullptr && history->can_redo())) {
            history->redo();
        }

        ImGui::Separator();
        std::string selected_instance;
        const formats::MapEntity* selected_pointer = nullptr;
        const bool selected =
            parts_.selection.entity(selected_instance, selected_pointer);
        if (ImGui::MenuItem("Delete", "Del", false, selected)) {
            parts_.edits.remove();
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, selected)) {
            parts_.edits.duplicate();
        }
        parts_.edits.menu_items(selected);
        ImGui::EndMenu();
    }

    if (menu("View")) {
        parts_.view_menu.draw();
        ImGui::EndMenu();
    }

    if (menu("Play")) {
        parts_.play_menu.draw();
        ImGui::EndMenu();
    }

    if (menu("Settings")) {
        if (ImGui::MenuItem("Preferences...")) {
            parts_.preferences.open();
        }
        if (ImGui::MenuItem(
                help_texts::label(HelpPanel::Menus, "Reset settings"))) {
            parts_.prefs_sync.reset_settings();
        }
        help_tips::item(HelpPanel::Menus, "Reset settings");
        ImGui::EndMenu();
    }

    if (menu("Help")) {
        if (ImGui::MenuItem(help_texts::label(HelpPanel::Menus, "Keys"),
                            "F1")) {
            parts_.help_window.open();
        }
        help_tips::item(HelpPanel::Menus, "Keys");
        if (ImGui::MenuItem("About")) {
            parts_.about.open();
        }
        ImGui::EndMenu();
    }

    parts_.transform.toolbar();
    parts_.terrain_tools.toolbar();
    const float height = ImGui::GetWindowSize().y;
    ImGui::EndMainMenuBar();
    parts_.shortcuts.poll();
    parts_.transform.keys();
    return height;
}

bool MainMenu::menu(const char* name) {
    const bool open = ImGui::BeginMenu(name);
    if (force_menu_ == name) {
        ImGuiIO& io = ImGui::GetIO();
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        io.AddMousePosEvent((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        if (force_step_ == 1 || force_step_ == 2) {
            io.AddMouseButtonEvent(0, force_step_ == 1);
        }
        if (++force_step_ > 2) {
            force_menu_.clear();
        }
    }
    return open;
}

}  // namespace skynet::editor
