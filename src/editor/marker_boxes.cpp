#include "editor/marker_boxes.h"

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "retroeng/editor/selection_outline.h"
#include "retroeng/render/material.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/entity_picking.h"
#include "editor/shown_level.h"
#include "editor/view_choices.h"
#include "formats/map_file.h"
#include "render/level.h"

namespace skynet::editor {

namespace {

using retroeng::Vec4;

}  // namespace

MarkerBoxes::MarkerBoxes(ShownLevel& shown, EditorWindow& window,
                         const ViewChoices& view)
    : shown_(shown), window_(window), view_(view) {}

void MarkerBoxes::draw() {
    if (!shown_.level() || !shown_.picking() || !window_.renderer()) {
        return;
    }

    const auto build = [this](bool shown, EntityKind kind,
                              retroeng::render::MeshHandle mesh) {
        gizmo_vertices_.clear();
        if (shown) {
            for (const formats::MapEntity& e :
                 shown_.level()->map().entities()) {
                if (EditorWorld::kind_of(e) != kind) {
                    continue;
                }
                const retroeng::editor::PickTarget* target =
                    shown_.picking()->target(e.file_offset);
                if (target != nullptr) {
                    retroeng::editor::SelectionOutline::box(
                        gizmo_vertices_, target->min, target->max);
                }
            }
        }
        if (!gizmo_vertices_.empty()) {
            window_.renderer()->update_mesh(mesh, gizmo_vertices_.data(),
                                            gizmo_vertices_.size());
        }
        return gizmo_vertices_.size();
    };

    if (gizmos_stale_) {
        gizmos_stale_ = false;
        marker_vertex_count_ = static_cast<int>(
            build(view_.markers, EntityKind::Marker, marker_gizmos_));
        light_vertex_count_ = static_cast<int>(
            build(view_.lights, EntityKind::Light, light_gizmos_));
    }

    if (marker_vertex_count_ > 0) {
        retroeng::render::Material material = retroeng::render::Material::flat(
            Vec4{0.2f, 0.9f, 1.0f, 1.0f},
            retroeng::editor::SelectionOutline::state);
        material.unfogged = true;
        window_.renderer()->draw_lines(marker_gizmos_, 0, marker_vertex_count_,
                                       material);
    }

    if (light_vertex_count_ > 0) {
        retroeng::render::Material material = retroeng::render::Material::flat(
            Vec4{1.0f, 0.55f, 0.15f, 1.0f},
            retroeng::editor::SelectionOutline::state);
        material.unfogged = true;
        window_.renderer()->draw_lines(light_gizmos_, 0, light_vertex_count_,
                                       material);
    }
}

void MarkerBoxes::make() {
    marker_gizmos_ = window_.renderer()->create_dynamic_mesh(256);
    light_gizmos_ = window_.renderer()->create_dynamic_mesh(256);
}

}  // namespace skynet::editor
