#include "editor/entity_details.h"

#include <algorithm>
#include <climits>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "data/mod_robots.h"
#include "editor/edit_document.h"
#include "editor/editor_world.h"
#include "editor/place_palette.h"
#include "editor/trigger_graph.h"
#include "gameplay/campaign/pickup_table.h"
#include "assets/mods/sprite_models.h"

namespace skynet::editor {
namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;

constexpr int u16_max = 0xFFFF;
constexpr int byte_max = 255;
// A robot marker's death bit: param8 is the act its death fires (state bit 4).
constexpr int death_bit = 4;

DetailRow int_row(std::string label, int value, int min, int max,
                  std::optional<std::string> field) {
    DetailRow row;
    row.label = std::move(label);
    row.kind = DetailKind::Int;
    row.value = value;
    row.min = min;
    row.max = max;
    row.field = std::move(field);
    return row;
}

DetailRow bool_row(std::string label, bool on,
                   std::optional<std::string> field, int mask = 0) {
    DetailRow row;
    row.label = std::move(label);
    row.kind = DetailKind::Bool;
    row.value = on ? 1 : 0;
    row.min = 0;
    row.max = 1;
    row.field = std::move(field);
    row.mask = mask;
    return row;
}

DetailRow text_row(std::string label, std::string text) {
    DetailRow row;
    row.label = std::move(label);
    row.kind = DetailKind::Text;
    row.value = 0;
    row.text = std::move(text);
    return row;
}

DetailRow choice_row(std::string label, int value, int min, int max,
                     std::string field, std::vector<DetailChoice> choices) {
    DetailRow row;
    row.label = std::move(label);
    row.kind = DetailKind::Choice;
    row.value = value;
    row.min = min;
    row.max = max;
    row.field = std::move(field);
    row.choices = std::move(choices);
    return row;
}

const MapEntity& entity_at(const MapFile& map, int key) {
    const MapEntity* e = map.try_get_entity_at(key);
    if (e == nullptr) {
        throw mods::MapLayerException(
            "@" + std::to_string(key) + ": the map has no entity under that key");
    }
    return *e;
}

std::vector<DetailChoice> act_choices() {
    std::vector<DetailChoice> choices;
    for (const ActInfo& act : ActCatalog::all()) {
        choices.push_back(DetailChoice{act.id, act.name});
    }
    return choices;
}

/// The acts as the panel names them, words first ("demolish  (0x1B)");
/// `current` added when the catalog lacks it, so the stored value stays
/// selectable.
std::vector<DetailChoice> act_names(int current) {
    std::vector<DetailChoice> names;
    bool known = false;
    for (const ActInfo& act : ActCatalog::all()) {
        names.push_back(
            DetailChoice{act.id, TriggerChains::act_title(act.id)});
        known = known || act.id == current;
    }
    if (!known) {
        names.insert(names.begin(),
                     DetailChoice{current, "unknown  (" +
                                               std::to_string(current) + ")"});
    }
    return names;
}

DetailRow row_of(const GraphParam& p) {
    if (p.read_only()) {
        DetailRow row;
        row.label = p.name;
        row.kind = DetailKind::Text;
        row.value = p.value;
        row.min = p.value;
        row.max = p.value;
        row.text = p.type == ParamType::Text ? p.text : std::to_string(p.value);
        return row;
    }
    if (p.type == ParamType::Bool) {
        return bool_row(p.name, p.value != 0, p.field, p.mask);
    }
    return int_row(p.name, p.value, p.min, p.max, p.field);
}

std::vector<DetailRow> kind_rows(const MapFile& map, const MapEntity& e,
                                 EntityKind kind,
                                 const std::vector<DetailChoice>& robot_types) {
    switch (kind) {
        case EntityKind::Prop:
        case EntityKind::Actor: {
            std::vector<DetailChoice> names;
            const std::vector<std::string>& table = map.names();
            names.reserve(table.size());
            for (std::size_t i = 0; i < table.size(); ++i) {
                names.push_back(
                    DetailChoice{static_cast<int>(i), table[i]});
            }
            const int top = std::max(0, static_cast<int>(names.size()) - 1);
            return {
                choice_row("model", e.name_index, 0, top, "nameIndex",
                           std::move(names)),
                bool_row("actor", e.is_actor(), "actor"),
            };
        }
        case EntityKind::Robot: {
            std::vector<DetailChoice> types = robot_types;
            const bool known =
                std::any_of(types.begin(), types.end(),
                            [&](const DetailChoice& c) {
                                return c.value == e.enemy_type;
                            });
            if (!known) {
                types.push_back(DetailChoice{
                    e.enemy_type,
                    std::to_string(e.enemy_type) + " (not in the table)"});
            }
            DetailRow death_act =
                int_row("death act", e.param8, 0, byte_max, "param8");
            death_act.names = act_names(e.param8);
            return {
                choice_row("robot type", e.enemy_type, 0,
                           data::ModRobots::max_type, "enemy", std::move(types)),
                bool_row("convoy", e.convoy, "convoy"),
                int_row("dormant for", e.param16, 0, u16_max, "param16"),
                bool_row("on death", (e.state_byte & (1 << death_bit)) != 0,
                         "state", 1 << death_bit),
                std::move(death_act),
            };
        }
        case EntityKind::Pickup: {
            std::vector<DetailChoice> items;
            if (const auto table = campaign::PickupTable::items()) {
                for (const auto& [sprite, item] : *table) {
                    items.push_back(DetailChoice{
                        sprite, item.message_key + "  (" +
                                    mods::SpriteModels::key_of(sprite) +
                                    ")"});
                }
            }
            return {choice_row("item", e.sprite_index, 0, u16_max, "sprite",
                               std::move(items))};
        }
        case EntityKind::Light: {
            // The colour row says nothing a DOS lamp has: MCP only.
            DetailRow colour =
                text_row("colour", "white (the DOS record has none)");
            colour.view = DetailView::Hidden;
            return {
                int_row("intensity", e.light_intensity, 0, u16_max, "light"),
                int_row("range (enable)", e.light_enable, 0, u16_max,
                        "lightEnable"),
                std::move(colour),
            };
        }
        case EntityKind::Sprite:
            return {
                int_row("sprite", e.sprite_index, 0, u16_max, "sprite"),
                text_row("bank/record",
                         mods::SpriteModels::key_of(e.sprite_index)),
            };
        default: {
            DetailRow marker =
                text_row("marker type", std::to_string(e.marker_type));
            const std::string name = PlacePalette::marker_name(e.marker_type);
            marker.shown = name.empty() ? marker.text
                                        : name + "  (" + marker.text + ")";
            return {std::move(marker)};
        }
    }
}

// ---- one entity's rows ------------------------------------------------------
std::vector<DetailSection> sections(const MapFile& map, const MapEntity& e,
                                    const std::vector<DetailChoice>& robot_types) {
    // Angles as DOS keeps them (-1536 is as good as 512): the panel wraps what
    // it types.
    const bool turns = e.variant() == MapEntityVariant::Mesh;
    std::vector<DetailRow> rows_transform = {
        int_row("x", e.x, INT_MIN, INT_MAX, "x"),
        int_row("y", e.y, INT_MIN, INT_MAX, "y"),
        int_row("z", e.z, INT_MIN, INT_MAX, "z"),
    };
    if (turns) {
        rows_transform.push_back(int_row("pitch", e.pitch, INT_MIN, INT_MAX, "pitch"));
        rows_transform.push_back(int_row("yaw", e.yaw, INT_MIN, INT_MAX, "yaw"));
        rows_transform.push_back(int_row("roll", e.roll, INT_MIN, INT_MAX, "roll"));
    }

    const EntityKind kind = EditorWorld::kind_of(e);
    const char* kind_name = "Prop";
    switch (kind) {
        case EntityKind::Prop: kind_name = "Prop"; break;
        case EntityKind::Actor: kind_name = "Actor"; break;
        case EntityKind::Light: kind_name = "Light"; break;
        case EntityKind::Robot: kind_name = "Robot"; break;
        case EntityKind::Pickup: kind_name = "Pickup"; break;
        case EntityKind::Sprite: kind_name = "Sprite"; break;
        case EntityKind::Marker: kind_name = "Marker"; break;
    }
    std::vector<DetailRow> own = kind_rows(map, e, kind, robot_types);

    // The trigger: act and next, then the act's parameters as the graph has
    // them (a field shown above left out).
    std::set<std::string> shown;
    for (const DetailRow& row : own) {
        shown.insert(row.key());
    }
    std::vector<DetailRow> triggers;
    if (e.marker_type < 0) {
        DetailRow act =
            choice_row("act", e.act_type, 0, byte_max, "act", act_choices());
        act.names = act_names(e.act_type);
        triggers.push_back(std::move(act));
    }
    triggers.push_back(
        int_row("next", e.link_next, INT_MIN, INT_MAX, "next"));
    for (const GraphParam& p : graph_params(e)) {
        DetailRow row = row_of(p);
        if (shown.count(row.key()) == 0) {
            triggers.push_back(std::move(row));
        }
    }

    return {
        DetailSection{"Transform", std::move(rows_transform)},
        DetailSection{kind_name, std::move(own)},
        DetailSection{"Trigger", std::move(triggers)},
    };
}

}  // namespace

std::string DetailRow::key() const {
    return field ? *field + "&" + std::to_string(mask) : "text " + label;
}

std::string DetailRow::show(int wanted) const {
    for (const DetailChoice& choice : choices) {
        if (choice.value == wanted) {
            return choice.label;
        }
    }
    return std::to_string(wanted);
}

std::vector<DetailSection> EntityDetails::of(
    const MapFile& map, const std::vector<MapEntity>& selection,
    const std::vector<DetailChoice>& robot_types) {
    if (selection.empty()) {
        return {};
    }

    std::vector<std::vector<DetailSection>> each;
    each.reserve(selection.size());
    for (const MapEntity& e : selection) {
        each.push_back(sections(map, e, robot_types));
    }
    if (each.size() == 1) {
        return each[0];
    }

    // The sections and rows every entity has; a value they differ in is null.
    std::vector<DetailSection> merged;
    for (const DetailSection& section : each[0]) {
        std::vector<const DetailSection*> others;
        bool missing = false;
        for (std::size_t i = 1; i < each.size(); ++i) {
            const DetailSection* found = nullptr;
            for (const DetailSection& candidate : each[i]) {
                if (candidate.title == section.title) {
                    found = &candidate;
                    break;
                }
            }
            if (found == nullptr) {
                missing = true;
                break;
            }
            others.push_back(found);
        }
        if (missing) {
            continue;
        }

        std::vector<DetailRow> rows;
        for (const DetailRow& row : section.rows) {
            std::vector<const DetailRow*> same;
            bool absent = false;
            for (const DetailSection* other : others) {
                const DetailRow* found = nullptr;
                for (const DetailRow& candidate : other->rows) {
                    if (candidate.key() == row.key()) {
                        found = &candidate;
                        break;
                    }
                }
                if (found == nullptr) {
                    absent = true;
                    break;
                }
                same.push_back(found);
            }
            if (absent) {
                continue;
            }

            DetailRow copy = row;
            const bool values_same = std::all_of(
                same.begin(), same.end(), [&](const DetailRow* other) {
                    return other->value == row.value;
                });
            const bool texts_same = std::all_of(
                same.begin(), same.end(), [&](const DetailRow* other) {
                    return other->text == row.text;
                });
            if (values_same) {
                copy.value = row.value;
            } else {
                copy.value.reset();
            }
            copy.text = texts_same ? row.text : std::string(mixed);
            if (!texts_same) {
                copy.shown.clear();
            }
            rows.push_back(std::move(copy));
        }

        merged.push_back(DetailSection{section.title, std::move(rows)});
    }
    return merged;
}

void EntityDetails::set(EditDocument& doc, const std::string& layer,
                        const std::vector<int>& keys, const DetailRow& row,
                        int value, DetailCommit commit) {
    if (row.read_only()) {
        throw mods::MapLayerException("\"" + row.label +
                                            "\" is not edited here");
    }
    if (value < row.min || value > row.max) {
        throw mods::MapLayerException(
            row.label + " " + std::to_string(value) + " is not " +
            std::to_string(row.min) + "-" + std::to_string(row.max));
    }

    const std::string& field = *row.field;
    const std::string label = "Set " + row.label;

    // One entity's field: a plain set, which a drag merges.
    if (keys.size() == 1 && field != "act") {
        if (commit == DetailCommit::Step) {
            doc.end_drag();
        }
        const MapEntity& e = entity_at(doc.map(layer), keys[0]);
        doc.set_fields(layer, keys[0], {{field, row.raw(e.state_byte, value)}},
                       std::nullopt, label);
        if (commit == DetailCommit::Step) {
            doc.end_drag();
        }
        return;
    }

    doc.end_drag();
    doc.group(label, [&] {
        for (const int key : keys) {
            if (field == "act") {
                GraphEdits::set_act(doc, layer, key, value);
                continue;
            }
            const MapEntity& e = entity_at(doc.map(layer), key);
            doc.set_fields(layer, key,
                           {{field, row.raw(e.state_byte, value)}},
                           std::nullopt, label);
        }
    });
    doc.end_drag();
}

}  // namespace skynet::editor
