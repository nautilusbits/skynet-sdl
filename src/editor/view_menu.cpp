#include "editor/view_menu.h"

#include <cstdio>

#include <imgui.h>

#include "retroeng/core/world_definition.h"
#include "retroeng/editor/window_tracker.h"
#include "core/look.h"
#include "editor/details_panel.h"
#include "editor/editor_assets.h"
#include "editor/editor_camera.h"
#include "editor/editor_effects.h"
#include "editor/editor_layout.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/help_tips.h"
#include "editor/link_lines.h"
#include "editor/marker_boxes.h"
#include "editor/mission_opener.h"
#include "editor/panel_widgets.h"
#include "editor/prefs_file.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/transform_tool.h"
#include "editor/trigger_graph_panel.h"
#include "editor/view_choices.h"

namespace skynet::editor {

namespace {

/// View > Look's items: FLAT is the ORIGINAL look with its solids untextured.
struct LookItem {
    const char* name;
    Look look;
    Surfaces surfaces;
};

constexpr LookItem look_items[] = {
    {"ORIGINAL", Look::Original, Surfaces::Textured},
    {"ENHANCED", Look::Enhanced, Surfaces::Textured},
    {"FLAT", Look::Original, Surfaces::Flat},
};

}  // namespace

ViewMenu::ViewMenu(const ViewMenuParts& parts) : parts_(parts) {}

void ViewMenu::draw() {
    if (ImGui::BeginMenu("Look")) {
        for (const LookItem& item : look_items) {
            const bool current = parts_.view.settings.look == item.look &&
                                 parts_.view.surfaces == item.surfaces;
            if (!ImGui::MenuItem(item.name, "", current) || current) {
                continue;
            }
            parts_.view.settings.look = item.look;
            parts_.view.surfaces = item.surfaces;
            parts_.opener.reload();
        }
        ImGui::EndMenu();
    }

    ImGui::Separator();
    bool outliner = parts_.prefs.show_outliner;
    bool properties = parts_.prefs.show_properties;
    bool place = parts_.prefs.show_place;
    bool mission = parts_.prefs.show_mission;
    bool validation = parts_.prefs.show_validation;
    bool log = parts_.prefs.show_log;
    bool panels = ImGui::MenuItem("Outliner", "", &outliner);
    panels |= ImGui::MenuItem("Details", "", &properties);
    panels |= ImGui::MenuItem("Place", "", &place);
    // The Triggers panel is Details' Trigger section now.
    const bool triggers = ImGui::MenuItem("Triggers");
    help_tips::item(HelpPanel::Menus, "Triggers");
    if (triggers) {
        properties = true;
        panels = true;
        parts_.details.reveal_trigger();
    }
    panels |= ImGui::MenuItem("Mission", "", &mission);
    panels |= ImGui::MenuItem("Validation", "", &validation);
    help_tips::item(HelpPanel::Menus, "Validation");
    panels |= ImGui::MenuItem("Log", "", &log);
    if (panels) {
        parts_.prefs.show_outliner = outliner;
        parts_.prefs.show_properties = properties;
        parts_.prefs.show_place = place;
        parts_.prefs.show_mission = mission;
        parts_.prefs.show_validation = validation;
        parts_.prefs.show_log = log;
        parts_.prefs_file.mark();
    }

    bool assets = parts_.assets.visible();
    if (ImGui::MenuItem("Assets", "", &assets)) {
        parts_.assets.set_visible(assets);
    }
    if (ImGui::MenuItem("Tables", "", &parts_.tables.visible())) {
        parts_.assets.ready();
    }
    help_tips::item(HelpPanel::Menus, "Tables");
    if (ImGui::MenuItem("Effect editor", "", &parts_.effects.visible())) {
        parts_.assets.ready();
    }
    help_tips::item(HelpPanel::Menus, "Effect editor");

    ImGui::MenuItem("Trigger graph", "", &parts_.graph.visible());

    if (ImGui::MenuItem("Reset layout")) {
        parts_.layout.reset();
    }

    if (parts_.window.tracker() != nullptr) {
        const bool fullscreen = parts_.window.tracker()->fullscreen();
        if (ImGui::MenuItem("Fullscreen", "F11", fullscreen)) {
            parts_.window.tracker()->set_fullscreen(!fullscreen);
        }
    }

    bool links = parts_.view.links;
    if (ImGui::MenuItem("Link lines", "", &links)) {
        parts_.view.links = links;
        parts_.links.invalidate();
    }
    help_tips::item(HelpPanel::Menus, "Link lines");

    ImGui::Separator();
    bool markers = parts_.view.markers;
    bool lights = parts_.view.lights;
    // Both drawn before the test: || would skip the second.
    const bool markers_set = ImGui::MenuItem("Markers", "", &markers);
    help_tips::item(HelpPanel::Menus, "Markers");
    const bool lights_set = ImGui::MenuItem("Lights", "", &lights);
    help_tips::item(HelpPanel::Menus, "Lights");
    if (markers_set || lights_set) {
        parts_.view.markers = markers;
        parts_.view.lights = lights;
        parts_.markers.invalidate();
    }

    bool sprites = parts_.view.sprites;
    if (ImGui::MenuItem("Sprites", "", &sprites)) {
        parts_.view.sprites = sprites;
        parts_.shown.apply_sprites();
    }

    bool robots = parts_.view.robots;
    if (ImGui::MenuItem("Robots", "", &robots)) {
        parts_.view.robots = robots;
        // The static robots are part of the level's world mesh: it is built
        // again.
        parts_.opener.reload();
    }
    help_tips::item(HelpPanel::Menus, "Robots");

    // The enhanced look's lamp-post pools, flames, smoke, embers and dust
    // (nothing in ORIGINAL).
    bool effects = parts_.view.effects;
    if (ImGui::MenuItem("Effects", "", &effects,
                        parts_.view.settings.look == Look::Enhanced)) {
        parts_.view.effects = effects;
        parts_.opener.reload();
    }
    help_tips::item(HelpPanel::Menus, "Effects");

    ImGui::Separator();
    parts_.transform.snap_menu();
    ImGui::Separator();

    float speed = parts_.prefs.camera_speed;
    float fov = parts_.prefs.field_of_view;
    bool camera = ImGui::SliderFloat("Camera speed", &speed, 100.0f, 10000.0f,
                                     "%.0f", ImGuiSliderFlags_Logarithmic);
    camera |= ImGui::SliderFloat("FOV", &fov, 30.0f, 120.0f, "%.0f deg");
    if (camera) {
        parts_.prefs.camera_speed = speed;
        parts_.prefs.field_of_view = fov;
        parts_.prefs_file.mark();
    }

    view_distance_slider(parts_.prefs_file);

    if (ImGui::MenuItem("Reset camera to the player start", "Home")) {
        parts_.camera.to_start();
    }

    const bool go_to = ImGui::BeginMenu(
        help_texts::label(HelpPanel::Menus, "Go to instance"),
        parts_.session.world() != nullptr);
    help_tips::item(HelpPanel::Menus, "Go to instance");
    if (go_to) {
        if (parts_.session.world() != nullptr) {
            for (const retroeng::WorldInstance& instance :
                 parts_.session.world()->world().instances()) {
                char label[160];
                std::snprintf(label, sizeof(label), "%s  MAP.%03d",
                              instance.id.c_str(),
                              EditorWorld::map_of(instance));
                const bool shown = parts_.shown.instance() &&
                                   *parts_.shown.instance() == instance.id;
                if (ImGui::MenuItem(label, "", shown) &&
                    (!parts_.shown.instance() ||
                     *parts_.shown.instance() != instance.id)) {
                    parts_.selection.set_primary(OutlinerItem{instance.id, -1});
                    parts_.opener.show_next(instance.id);
                }
            }
        }
        ImGui::EndMenu();
    }
}

}  // namespace skynet::editor
