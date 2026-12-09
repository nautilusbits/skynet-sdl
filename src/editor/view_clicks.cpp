#include "editor/view_clicks.h"

#include <cstdio>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "editor/editor_camera.h"
#include "editor/editor_layout.h"
#include "editor/editor_options.h"
#include "editor/editor_world.h"
#include "editor/entity_picking.h"
#include "editor/level_terrain.h"
#include "editor/place_panel.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/transform_tool.h"
#include "editor/trigger_graph_panel.h"
#include "editor/trigger_section.h"
#include "editor/view_area.h"
#include "editor/view_click.h"
#include "editor/viewport.h"
#include "render/level.h"

namespace skynet::editor {

namespace {

using retroeng::Vec2;
using retroeng::editor::PickRay;

}  // namespace

ViewClicks::ViewClicks(const EditorOptions& options, ShownLevel& shown,
                       Selection& selection, EditorCamera& camera,
                       Viewport& viewport, EditorLayout& layout,
                       LevelTerrain& terrain, TriggerGraphPanel& graph,
                       TriggerSection& triggers, PlacePanel& place,
                       TransformTool& transform, ViewClick& click)
    : options_(options),
      shown_(shown),
      selection_(selection),
      camera_(camera),
      viewport_(viewport),
      layout_(layout),
      terrain_(terrain),
      graph_(graph),
      triggers_(triggers),
      place_(place),
      transform_(transform),
      click_(click) {}

void ViewClicks::click() {
    // A click on a gizmo handle drags, it does not pick.
    if (transform_.takes_click()) {
        return;
    }

    const ViewArea area = viewport_.area();
    if (click_.armed) {
        place_.place_at(viewport_.mouse().x, viewport_.mouse().y, area.size.x,
                        area.size.y);
        return;
    }

    pick_at(viewport_.mouse().x, viewport_.mouse().y, area.size.x, area.size.y);
}

bool ViewClicks::scripted() {
    if (!options_.click || click_done_ || !layout_.acted() ||
        viewport_.drawn_area().size.x < 1.0f) {
        return true;
    }

    click_done_ = true;
    const Vec2 size = viewport_.drawn_area().size;
    if (!click_.armed) {
        pick_at(options_.click->x, options_.click->y, size.x, size.y);
        return true;
    }
    return place_.place_at(options_.click->x, options_.click->y, size.x, size.y)
        .has_value();
}

std::optional<int> ViewClicks::pick_at(float x, float y, float width,
                                       float height) {
    if (!shown_.picking() || !shown_.instance() || !shown_.level()) {
        return std::nullopt;
    }

    ViewArea area;
    area.size = Vec2{width, height};
    const PickRay ray = camera_.ray(area, Vec2{x, y});
    const std::optional<int> offset = shown_.picking()->pick(
        ray, shown_.level()->outdoor() ? terrain_.ground_field() : nullptr,
        shown_.unpickable());
    if (!offset) {
        char line[128];
        std::snprintf(line, sizeof(line), "Pick at %.0f, %.0f: nothing", x, y);
        retroeng::Log::info("Edit", line);
        return std::nullopt;
    }

    if (graph_.pick(*offset)) {
        return offset;
    }

    if (click_.link_from) {
        // Pick in view (Details' Trigger section): the click sets the link's next and
        // the selection stays.
        const std::pair<std::string, int> from = *click_.link_from;
        click_.link_from.reset();
        triggers_.set_next(from.first, from.second, *offset);
        return offset;
    }

    if (!selection_.add(OutlinerItem{*shown_.instance(), *offset})) {
        selection_.select(OutlinerItem{*shown_.instance(), *offset});
    }

    char line[256];
    std::snprintf(line, sizeof(line),
                  "Pick at %.0f, %.0f of %.0f x %.0f from %.2f,%.2f,%.2f yaw "
                  "%.3f pitch %.3f: %s @%d",
                  x, y, width, height, camera_.eye.x, camera_.eye.y,
                  camera_.eye.z, camera_.yaw * 180.0f / 3.14159265358979323846f,
                  camera_.pitch * 180.0f / 3.14159265358979323846f,
                  shown_.instance()->c_str(), *offset);
    retroeng::Log::info("Edit", line);
    return offset;
}

}  // namespace skynet::editor
