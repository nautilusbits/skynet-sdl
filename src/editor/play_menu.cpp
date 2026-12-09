#include "editor/play_menu.h"

#include <optional>
#include <string>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "editor/editor_session.h"
#include "editor/help_tips.h"
#include "editor/inspect_model.h"
#include "editor/play_test_runner.h"
#include "editor/preview_player.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/trigger_driver.h"
#include "formats/map_file.h"

namespace skynet::editor {

PlayMenu::PlayMenu(EditorSession& session, ShownLevel& shown,
                   Selection& selection, PreviewPlayer& preview,
                   PlayTestRunner& play_test, InspectModel& inspect)
    : session_(session),
      shown_(shown),
      selection_(selection),
      preview_(preview),
      play_test_(play_test),
      inspect_(inspect) {}

void PlayMenu::draw() {
    const bool shown =
        session_.doc() != nullptr && shown_.instance().has_value();
    if (ImGui::MenuItem("Preview", "F5", false, shown)) {
        preview_.start(false);
    }
    help_tips::item(HelpPanel::Menus, "Preview");
    if (ImGui::MenuItem("Preview from camera", "Shift+F5", false, shown)) {
        preview_.start(true);
    }
    help_tips::item(HelpPanel::Menus, "Preview from camera");
    // The preview's debug lines and labels; F8 in the preview.
    if (ImGui::MenuItem("Inspect", "F8", inspect_.on(InspectPart::Window))) {
        flip_inspect();
    }
    help_tips::item(HelpPanel::Menus, "Inspect");

    ImGui::Separator();
    const bool running = play_test_.running();
    const bool mission =
        session_.doc() != nullptr && session_.doc()->mission() != nullptr;
    if (ImGui::MenuItem(
            running ? "Reload in game window" : "Play-test in game window",
            "Ctrl+F5", false, mission && shown)) {
        play_test_.start(false);
    }
    help_tips::item(HelpPanel::Menus, "Play-test in game window");
    if (ImGui::MenuItem("Play-test from camera", "Ctrl+Shift+F5", false,
                        !running && mission && shown)) {
        play_test_.start(true);
    }

    ImGui::Separator();
    std::string instance;
    const formats::MapEntity* entity = nullptr;
    const bool selected = selection_.entity(instance, entity);
    if (ImGui::MenuItem("Fire trigger in Preview", "F6", false, selected)) {
        fire_selected();
    }
    help_tips::item(HelpPanel::Menus, "Fire trigger");
}

void PlayMenu::keys() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        play_test_.start(io.KeyShift);
    } else if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        preview_.start(io.KeyShift);
    } else if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) {
        fire_selected();
    } else if (ImGui::IsKeyPressed(ImGuiKey_F8, false)) {
        flip_inspect();
    }
}

void PlayMenu::flip_inspect() {
    inspect_.set(InspectPart::Window, inspect_.on(InspectPart::Window)
                                          ? Toggle::Off
                                          : Toggle::On);
}

bool PlayMenu::fire_selected() {
    std::string instance;
    const formats::MapEntity* entity = nullptr;
    if (session_.doc() == nullptr || !selection_.entity(instance, entity)) {
        retroeng::Log::warn("Fire", "Select a record of the shown level first");
        return false;
    }

    const std::optional<std::string> layer = session_.layer_of(instance);
    if (!layer) {
        return false;
    }

    const formats::MapFile& map = session_.doc()->map(*layer);
    const std::optional<FireResult> result =
        TriggerFire::fire(map, session_.transfrm(), entity->file_offset);
    if (!result) {
        return false;
    }

    for (const std::string& line : TriggerFire::describe(map, *result)) {
        retroeng::Log::info("Fire", line);
    }
    if (result->effects.empty()) {
        retroeng::Log::warn("Fire", "Nothing to fire: no preview");
        return false;
    }

    // The owner watches it happen: the preview from the camera sets the
    // record off in the running game.
    return preview_.start(true, PreviewFire{instance, entity->file_offset});
}

}  // namespace skynet::editor
