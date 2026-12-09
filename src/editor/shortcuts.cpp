#include "editor/shortcuts.h"

#include <optional>

#include <imgui.h>

#include "retroeng/editor/imgui_host.h"
#include "retroeng/editor/window_tracker.h"
#include "editor/editor_camera.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/help_tips.h"
#include "editor/help_window.h"
#include "editor/mission_browser.h"
#include "editor/mission_save.h"
#include "editor/place_panel.h"
#include "editor/play_menu.h"
#include "editor/selection_edits.h"
#include "editor/terrain_tools.h"
#include "editor/viewport.h"

namespace skynet::editor {

Shortcuts::Shortcuts(const ShortcutParts& parts) : parts_(parts) {}

void Shortcuts::poll() {
    if (parts_.window.imgui()->wants_text()) {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) {
        parts_.missions.open_missions();
    } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        parts_.save.save();
    } else if (io.KeyCtrl &&
               (ImGui::IsKeyPressed(ImGuiKey_Y, false) ||
                (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)))) {
        parts_.session.history().redo();
    } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        parts_.session.history().undo();
    } else if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) {
        if (parts_.window.tracker() != nullptr) {
            parts_.window.tracker()->set_fullscreen(
                !parts_.window.tracker()->fullscreen());
        }
    } else if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) {
        // The item or panel under the pointer, else the keys.
        if (const std::optional<HelpSubject> hovered = help_tips::hovered()) {
            parts_.help_window.open(*hovered);
        } else {
            parts_.help_window.open();
        }
    } else if (parts_.viewport.keys() &&
               ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
        parts_.camera.to_start();
    } else {
        parts_.place.keys();
        parts_.edits.keys();
        parts_.play_menu.keys();
        parts_.terrain_tools.keys();
    }
}

}  // namespace skynet::editor
