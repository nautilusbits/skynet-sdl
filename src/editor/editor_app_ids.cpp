// --check-ids: the mission's panels and windows drawn in each state that
// changes what they hold (an entity of every kind selected, each Terrain
// tool), every ImGui item recorded; an ID added twice to one window fails.
// Offscreen, a panel in an OS window of its own fails too: it showed on the
// desktop.

#include <algorithm>
#include <string>
#include <vector>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/platform/window.h"
#include "editor/editor_app.h"
#include "editor/editor_world.h"
#include "editor/id_check.h"
#include "editor/terrain_mode.h"

namespace skynet::editor {

namespace {

/// Frames a state is drawn for: docked windows take their place in the first.
constexpr int frames_per_state = 3;
constexpr float frame_seconds = 1.0f / 60.0f;
constexpr int terrain_tools = static_cast<int>(TerrainTool::Turn) + 1;

/// ImGui's windows of their own besides the main one (multi-viewports).
int own_windows() {
    int count = 0;
    const ImGuiViewport* main = ImGui::GetMainViewport();
    for (const ImGuiViewport* viewport : ImGui::GetPlatformIO().Viewports) {
        if (viewport != main && viewport->PlatformWindowCreated) {
            ++count;
        }
    }
    return count;
}

}  // namespace

int EditorApp::check_ids() {
    if (!IdCheck::available()) {
        retroeng::Log::error("Edit", "--check-ids: ImGui has no item hooks");
        return 1;
    }
    if (!window_.renderer() || !open_start()) {
        return 1;
    }

    IdCheck check;
    check.start();
    int shown_windows = 0;
    const auto draw_state = [this, &shown_windows]() {
        for (int i = 0; i < frames_per_state; ++i) {
            window_.window()->pump_events(input_);
            frame(frame_seconds, std::nullopt, std::nullopt);
            shown_windows = std::max(shown_windows, own_windows());
        }
    };

    // Every panel and window open at once.
    for (bool* shown : {&prefs_.show_outliner, &prefs_.show_properties,
                        &prefs_.show_place, &prefs_.show_mission,
                        &prefs_.show_validation, &prefs_.show_log}) {
        *shown = true;
    }
    assets_.set_visible(true);
    assets_.ready();
    tables_.visible() = true;
    effects_.visible() = true;
    graph_.visible() = true;
    missions_.open_missions();
    missions_.open_arenas();
    new_maps_.ask_map();
    new_maps_.ask_mission();
    mods_window_.open();
    preferences_.open();
    help_window_.open();
    about_.open();
    autosave_.open_list();
    draw_state();

    // Help's pages: every panel's, the items listed with their Technical part.
    for (int panel = 0; panel < static_cast<int>(HelpPanel::Count); ++panel) {
        help_window_.open(HelpSubject{static_cast<HelpPanel>(panel), nullptr});
        draw_state();
    }

    // Details (its trigger tools) and the graph hold one entity of each kind.
    if (shown_.instance() && session_.world() != nullptr) {
        const std::string instance = *shown_.instance();
        for (EntityKind kind : EditorWorld::kinds()) {
            const std::vector<formats::MapEntity>& entities =
                session_.world()->entities(instance, kind);
            if (entities.empty()) {
                continue;
            }

            selection_.select(OutlinerItem{instance, entities.front().file_offset});
            graph_.show_selected();
            draw_state();
        }
    }

    // The Terrain panel's rows differ per tool (Flatten's height, Paint's
    // tiles).
    terrain_tools_.set_mode(true);
    for (int tool = 0; tool < terrain_tools; ++tool) {
        terrain_tools_.brush().tool = static_cast<TerrainTool>(tool);
        draw_state();
    }
    terrain_tools_.set_mode(false);
    check.stop();

    const std::vector<std::string> conflicts = check.conflicts();
    for (const std::string& line : conflicts) {
        retroeng::Log::error("Edit", "ImGui ID conflict: " + line);
    }
    retroeng::Log::info("Edit", std::to_string(conflicts.size()) +
                                    " ImGui ID conflict(s)");

    if (options_.offscreen && shown_windows > 0) {
        retroeng::Log::error("Edit", "--offscreen showed " +
                                         std::to_string(shown_windows) +
                                         " panel window(s) on the desktop");
        return 1;
    }
    return conflicts.empty() ? 0 : 1;
}

}  // namespace skynet::editor
