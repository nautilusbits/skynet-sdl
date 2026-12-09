#include "editor/selection_outlines.h"

#include <cstddef>
#include <limits>
#include <string>

#include "retroeng/editor/picking.h"
#include "retroeng/editor/selection_outline.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/entity_drag.h"
#include "editor/entity_picking.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "formats/map_file.h"
#include "render/level.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

namespace {

using retroeng::Vec3;
using retroeng::Vec4;

/// The entities of a multiple selection outlined (SelectionOutline's own cap
/// of triangles applies to each).
constexpr int max_extra_outlines = 16;

/// The extra selection's outline colour.
constexpr Vec4 extra_colour{1.0f, 0.55f, 0.1f, 1.0f};

}  // namespace

SelectionOutlines::SelectionOutlines(ShownLevel& shown, Selection& selection,
                                     EditorWindow& window)
    : shown_(shown), selection_(selection), window_(window) {}

SelectionOutlines::~SelectionOutlines() = default;

void SelectionOutlines::make() {
    outline_ = std::make_unique<retroeng::editor::SelectionOutline>(
        *window_.renderer());
    extra_outlines_.clear();
    for (int i = 0; i < max_extra_outlines; ++i) {
        extra_outlines_.push_back(
            std::make_unique<retroeng::editor::SelectionOutline>(
                *window_.renderer()));
        extra_outlines_.back()->colour = extra_colour;
    }
}

void SelectionOutlines::draw() {
    if (!selection_.primary() || selection_.primary()->is_instance() ||
        selection_.primary()->instance != shown_.instance() ||
        !shown_.picking()) {
        return;
    }

    const retroeng::editor::PickTarget* target =
        shown_.picking()->target(selection_.primary()->entity);
    if (target == nullptr) {
        return;
    }
    retroeng::Vec3 min = target->min;
    retroeng::Vec3 max = target->max;
    const std::vector<retroeng::Vec3> moved =
        preview(selection_.primary()->entity, target->triangles, min, max);
    outline_->draw(min, max, moved.data(), moved.size());
    draw_extra();
}

void SelectionOutlines::draw_extra() {
    if (!shown_.picking() || !selection_.primary() ||
        selection_.primary()->is_instance() ||
        selection_.primary()->instance != shown_.instance()) {
        return;
    }

    std::size_t drawn = 0;
    for (const OutlinerItem& item : selection_.extra()) {
        if (item.instance != selection_.primary()->instance) {
            continue;
        }
        if (drawn >= extra_outlines_.size()) {
            break;
        }
        const retroeng::editor::PickTarget* target =
            shown_.picking()->target(item.entity);
        if (target == nullptr) {
            continue;
        }
        extra_outlines_[drawn++]->draw(target->min, target->max,
                                       target->triangles.data(),
                                       target->triangles.size());
    }
}

std::vector<Vec3> SelectionOutlines::preview(int key,
                                             const std::vector<Vec3>& triangles,
                                             Vec3& min, Vec3& max) {
    if (shown_.level() == nullptr) {
        return {};
    }
    const formats::MapEntity* shown =
        shown_.level()->map().try_get_entity_at(key);
    if (shown == nullptr) {
        return {};
    }

    std::string instance;
    const formats::MapEntity* now = nullptr;
    if (!selection_.entity(instance, now) || now->file_offset != key) {
        return {};
    }

    const auto place = [](const formats::MapEntity& entity) {
        const Vec3 euler = EntityDrag::turns(entity)
                               ? behaviour::BehaviourModel::euler(entity)
                               : Vec3::zero();
        return behaviour::BehaviourModel::placement(
            euler, behaviour::BehaviourModel::position(entity));
    };

    retroeng::Mat4 back;
    place(*shown).try_invert(back);
    const retroeng::Mat4 move = back * place(*now);
    if (move == retroeng::Mat4::identity()) {
        return {};
    }

    Vec3 lo{std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()};
    Vec3 hi{std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()};
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner{(i & 1) != 0 ? max.x : min.x,
                          (i & 2) != 0 ? max.y : min.y,
                          (i & 4) != 0 ? max.z : min.z};
        const Vec3 moved = retroeng::transform(corner, move);
        lo = retroeng::min(lo, moved);
        hi = retroeng::max(hi, moved);
    }

    preview_triangles_.clear();
    preview_triangles_.reserve(triangles.size());
    for (const Vec3& triangle : triangles) {
        preview_triangles_.push_back(retroeng::transform(triangle, move));
    }

    min = lo;
    max = hi;
    return preview_triangles_;
}

}  // namespace skynet::editor
