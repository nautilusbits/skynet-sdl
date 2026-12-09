#include "editor/details_model.h"

#include <cstddef>
#include <cstdio>
#include <exception>
#include <map>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/snap.h"
#include "assets/mods/map_layer.h"
#include "editor/edit_document.h"
#include "editor/editor_assets.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/entity_drag.h"
#include "editor/robot_type_edits.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/table_grid.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

namespace {

using retroeng::editor::Snap;

/// Runs an edit, a value out of the map's range logged rather than thrown (the
/// C# partials' Try).
template <typename Body>
void try_edit(Body&& body) {
    try {
        body();
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", e.what());
    }
}

}  // namespace

DetailsModel::DetailsModel(EditorSession& session, ShownLevel& shown,
                           Selection& selection, EditorAssets& assets)
    : session_(session), shown_(shown), selection_(selection), assets_(assets) {}

std::optional<DetailsSubject> DetailsModel::subject() const {
    if (!selection_.primary() || selection_.primary()->is_instance() ||
        session_.doc() == nullptr || !shown_.instance() ||
        selection_.primary()->instance != *shown_.instance()) {
        return std::nullopt;
    }
    const std::optional<std::string> layer =
        session_.layer_of(selection_.primary()->instance);
    if (!layer) {
        return std::nullopt;
    }

    // The records as the document has them now, not the world's caches.
    const formats::MapFile& map = session_.doc()->map(*layer);
    const formats::MapEntity* first =
        map.try_get_entity_at(selection_.primary()->entity);
    if (first == nullptr) {
        return std::nullopt;
    }

    DetailsSubject subject;
    subject.layer = *layer;
    subject.map = &map;
    subject.entities.push_back(*first);
    for (const OutlinerItem& item : selection_.extra()) {
        if (item.instance != selection_.primary()->instance) {
            continue;
        }
        if (const formats::MapEntity* e = map.try_get_entity_at(item.entity)) {
            subject.entities.push_back(*e);
        }
    }

    subject.keys.reserve(subject.entities.size());
    for (const formats::MapEntity& e : subject.entities) {
        subject.keys.push_back(e.file_offset);
    }
    return subject;
}

DetailsHeader DetailsModel::header(const DetailsSubject& subject) {
    if (subject.entities.size() > std::size_t{1}) {
        return DetailsHeader{
            std::to_string(subject.entities.size()) + " objects selected",
            "Ctrl+click adds or takes out; a value they differ in shows " +
                std::string(EntityDetails::mixed)};
    }

    const formats::MapEntity& e = subject.entities.front();
    const retroeng::Vec3 p = behaviour::BehaviourModel::position(e);
    char line[256];
    std::snprintf(line, sizeof line,
                  "%s, key 0x%X, cell %d,%d, world %.0f,%.0f,%.0f",
                  kind_name(EditorWorld::kind_of(e)).c_str(),
                  static_cast<unsigned int>(e.file_offset), e.cell_x, e.cell_z,
                  p.x, p.y, p.z);
    return DetailsHeader{EditorWorld::label(*subject.map, e), line};
}

TableGrid* DetailsModel::robots() const { return assets_.robot_grid(); }

std::vector<DetailSection> DetailsModel::sections(const DetailsSubject& subject) const {
    TableGrid* grid = robots();
    const std::vector<DetailChoice> choices =
        grid != nullptr ? RobotTypeEdits::choices(*grid) : std::vector<DetailChoice>{};
    return EntityDetails::of(*subject.map, subject.entities, choices);
}

void DetailsModel::set(const std::string& layer, const std::vector<int>& keys,
                       const DetailRow& row, int value, DetailCommit commit) {
    if (session_.doc() == nullptr) {
        return;
    }
    try {
        EntityDetails::set(*session_.doc(), layer, keys, row, value, commit);
    } catch (const mods::MapLayerException& e) {
        // A value that does not fit the map is logged, not thrown.
        retroeng::Log::warn("Edit", e.what());
    }
}

bool DetailsModel::is_angle(const DetailRow& row) {
    return row.field && (*row.field == "pitch" || *row.field == "yaw" || *row.field == "roll");
}

PanelUnit DetailsModel::unit(const DetailRow& row) {
    if (is_angle(row)) {
        return PanelUnit::Degrees;
    }
    return row.field && *row.field == "y" ? PanelUnit::Height : PanelUnit::Plain;
}

bool DetailsModel::is_position(const DetailRow& row) {
    return row.field && (*row.field == "x" || *row.field == "y" || *row.field == "z");
}

int DetailsModel::stored(const DetailRow& row, int value) {
    return is_angle(row) ? Snap::wrap_angle(value, EntityDrag::angle_units) : value;
}

std::optional<std::array<int, 3>> DetailsModel::fields(const std::string& property) const {
    std::string instance;
    const formats::MapEntity* entity = nullptr;
    const bool editable = property == position_property || property == angles_property;
    if (!editable || !selection_.entity(instance, entity) || !session_.layer_of(instance)) {
        return std::nullopt;
    }

    const bool angles = property != position_property;
    return std::array<int, 3>{
        EntityDrag::current(*entity, angles ? "pitch" : "x"),
        EntityDrag::current(*entity, angles ? "yaw" : "y"),
        EntityDrag::current(*entity, angles ? "roll" : "z"),
    };
}

void DetailsModel::set_fields(const std::string& property, const std::array<int, 3>& values) {
    std::string instance;
    const formats::MapEntity* entity = nullptr;
    if (!selection_.entity(instance, entity)) {
        return;
    }
    const std::optional<std::string> layer = session_.layer_of(instance);
    if (!layer) {
        return;
    }

    const bool angles = property != position_property;
    const char* fields[3] = {angles ? "pitch" : "x", angles ? "yaw" : "y",
                             angles ? "roll" : "z"};
    std::map<std::string, int> set{
        {fields[0], values[0]},
        {fields[1], values[1]},
        {fields[2], values[2]},
    };
    if (angles) {
        for (const char* field : fields) {
            if (set[field] != EntityDrag::current(*entity, field)) {
                set[field] = Snap::wrap_angle(set[field], EntityDrag::angle_units);
            }
        }
    }
    try_edit([&] {
        session_.doc()->set_fields(*layer, entity->file_offset, set, std::nullopt,
                                   angles ? "Rotate" : "Move");
    });
}

void DetailsModel::end_drag() {
    if (session_.doc() != nullptr) {
        session_.doc()->end_drag();
    }
}

}  // namespace skynet::editor
