// EditorApp's panels: the order they are drawn in and their default places.

#include <algorithm>
#include <cmath>

#include <imgui.h>

#include "retroeng/editor/imgui_host.h"
#include "retroeng/editor/window_tracker.h"
#include "editor/editor_app.h"

namespace skynet::editor {

using retroeng::Vec2;

void EditorApp::panels() {
    window_.tracker()->update();
    script_.place_windows();
    capture_.apply_to_imgui();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FontScaleMain = prefs_.ui_scale;
    style.FontSizeBase = prefs_.font_size;
    window_.imgui()->set_style_scale(prefs_.ui_scale);

    // The preview plays the mission in the view: its own overlay and no panels.
    if (preview_.running()) {
        layout_.dock_space(0.0f, 0.0f, true);
        preview_.overlay();
        return;
    }

    const float top = main_menu_.draw();
    const float bottom = status_bar_.draw(fps_, mcp_.status());
    layout_.dock_space(top, bottom);
    viewport_.draw(layout_.central_node(), camera_);
    dock_panels(top, bottom);

    windows();
    layout_.act();
    place_drag_.frame();
    prefs_file_.save_when_due();
}

void EditorApp::dock_panels(float top, float bottom) {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float side = std::max(260.0f, size.x * 0.22f);
    const float log_height = std::max(120.0f, size.y * 0.22f);
    const float height = size.y - log_height - top - bottom;
    if (prefs_.show_outliner) {
        outliner_.draw(Vec2{0.0f, top}, Vec2{side, height});
    }

    const float place_height =
        prefs_.show_place
            ? std::nearbyintf(height * (prefs_.show_properties ? 0.45f : 1.0f))
            : 0.0f;
    if (prefs_.show_properties) {
        details_.draw(Vec2{size.x - side, top},
                      Vec2{side, height - place_height});
    }

    if (prefs_.show_place) {
        place_.draw(Vec2{size.x - side, top + height - place_height},
                    Vec2{side, place_height});
    }

    const float middle = std::max(320.0f, side * 1.35f);
    const float upper = std::nearbyintf(height * 0.6f);
    if (prefs_.show_mission) {
        mission_panel_.draw(Vec2{side, top + upper},
                            Vec2{middle, height - upper});
    }

    if (prefs_.show_validation) {
        validation_.draw(Vec2{side + middle, top},
                         Vec2{middle, std::nearbyintf(height * 0.5f)});
    }

    // Assets and Tables fill the middle column under the triggers and mission
    // panels. The assets frame runs --command once even when the panel is
    // hidden.
    const float between = std::max(size.x - 2.0f * side, 320.0f);
    assets_.frame(
        Vec2{side, top}, Vec2{between, upper},
        prefs_.show_log ? size.y - log_height - bottom : size.y - bottom);
    tables_.frame(Vec2{side, top + upper}, Vec2{between, height - upper},
                  assets_.host());

    // The Effects window and the Trigger graph over the view's free part,
    // right of the middle panels.
    const float free_at =
        side + (prefs_.show_mission ? middle : 0.0f) +
        (prefs_.show_validation ? middle : 0.0f);
    const float free_end =
        size.x - ((prefs_.show_properties || prefs_.show_place) ? side : 0.0f);
    effects_.frame(Vec2{free_at, top}, free_end - free_at, height,
                   tables_.window());
    graph_.frame(Vec2{free_at, top}, free_end - free_at, height);

    terrain_panel_.draw(Vec2{size.x - side, top},
                        Vec2{side, std::nearbyintf(height * 0.7f)});

    if (prefs_.show_log) {
        log_.draw(Vec2{0.0f, size.y - log_height - bottom},
                  Vec2{size.x, log_height});
    }
}

void EditorApp::windows() {
    missions_.draw_missions();
    missions_.draw_arenas();
    new_maps_.draw_map();
    new_maps_.draw_mission();
    mods_window_.draw();
    preferences_.draw([this](EditorPrefs& p) { mcp_.settings_rows(p); });
    help_window_.draw();
    about_.draw();
    prompt_.draw();
    autosave_.draw();
    save_as_.draw();
    inspect_window_.draw(InspectMode::Editing);
    prefs_sync_.capture();
}

}  // namespace skynet::editor
