#include "editor/mcp_entity_tools.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "retroeng/core/json.h"
#include "retroeng/editor/mcp_result.h"
#include "editor/editor_assets.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/entity_arrange.h"
#include "editor/entity_clipboard.h"
#include "editor/mcp_args.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_entity_json.h"
#include "editor/mcp_registrar.h"
#include "editor/mcp_text.h"
#include "editor/mission_opener.h"
#include "editor/outliner_filter.h"
#include "editor/place_palette.h"
#include "editor/robot_type_edits.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/table_grid.h"
#include "editor/view_picker.h"

namespace skynet::editor {

namespace {

using mcp_args::integer;
using mcp_args::keys;
using mcp_args::opt_int;
using mcp_args::opt_text;
using mcp_args::text;
using mcp_args::words;
using mcp_text::contains_ci;
using mcp_text::iequals;
using mcp_text::joined;
using mcp_text::lower_ascii;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

std::optional<EntityKind> parse_entity_kind(std::string_view text) {
    const std::string name = lower_ascii(std::string(text));
    if (name == "prop")
        return EntityKind::Prop;
    if (name == "actor")
        return EntityKind::Actor;
    if (name == "light")
        return EntityKind::Light;
    if (name == "robot")
        return EntityKind::Robot;
    if (name == "pickup")
        return EntityKind::Pickup;
    if (name == "sprite")
        return EntityKind::Sprite;
    if (name == "marker")
        return EntityKind::Marker;
    return std::nullopt;
}

const char* detail_kind_lower(DetailKind kind) {
    switch (kind) {
        case DetailKind::Int:
            return "int";
        case DetailKind::Bool:
            return "bool";
        case DetailKind::Choice:
            return "choice";
        case DetailKind::Text:
            return "text";
    }
    return "int";
}

// The Outliner's search word for one of the query's typed filters.
void add_word(std::vector<std::string>& words, std::string_view prefix,
              const std::optional<int>& value) {
    if (value) {
        words.push_back(std::string(prefix) + std::to_string(*value));
    }
}

JsonItem row_json(const DetailRow& row) {
    JsonItem item = JsonItem::new_object();
    item.add("label", row.label);
    item.add("field", JsonItem::string_value(row.field));
    item.add("kind", detail_kind_lower(row.kind));
    if (row.kind == DetailKind::Text) {
        item.add("text", row.text);
        return item;
    }
    item.add("value", row.value ? JsonItem(*row.value) : JsonItem::null());
    item.add("min", row.min);
    item.add("max", row.max);
    if (!row.choices.empty()) {
        if (row.choices.size() <= 64) {
            JsonItem list = JsonItem::new_array();
            for (const DetailChoice& choice : row.choices) {
                JsonItem cell = JsonItem::new_object();
                cell.add("value", choice.value);
                cell.add("label", choice.label);
                list.add(std::move(cell));
            }
            item.add("choices", std::move(list));
        } else {
            item.add("choices", std::to_string(row.choices.size()) +
                                    " choices: pass the value, or a label as a "
                                    "string");
        }
    }
    return item;
}

}  // namespace

McpEntityTools::McpEntityTools(EditorSession& session, ShownLevel& shown,
                               EditorAssets& assets, McpCalls& calls)
    : session_(session), shown_(shown), assets_(assets), calls_(calls) {}

void McpEntityTools::add_to(McpRegistrar& to) {
    to.tool(
        "entity_query",
        "Finds the entities of an instance's map as the Outliner's filter "
        "does: kinds, search words, robot type, act, key, a DOS x/z area.",
        {{"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false},
         {"kinds", "string[]",
          "prop, actor, light, robot, pickup, sprite, marker (default every "
          "kind)",
          false},
         {"text", "string",
          "search words, all must match: a part of the row label, kind or "
          "robot name (\"raptor\", \"door\")",
          false},
         {"type", "integer", "robot type", false},
         {"act", "integer", "act id", false},
         {"key", "integer", "one key", false},
         {"minX", "integer", "DOS x at least", false},
         {"maxX", "integer", "DOS x at most", false},
         {"minZ", "integer", "DOS z at least", false},
         {"maxZ", "integer", "DOS z at most", false},
         {"limit", "integer", "most entities listed (default 200)", false}},
        [this](const JsonItem& a) { return query(a); });

    to.tool("entity_get",
            "An entity's Details rows (sections Transform, its kind, Trigger: "
            "label, field, value, range, choices) and its raw properties.",
            {{"key", "integer", "entity key", true},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return get(a); });

    to.tool(
        "entity_set",
        "Sets one Details row (by its label or field, e.g. x, yaw, robot "
        "type, act, next, dormant for) on one or more entities: one undo "
        "step.",
        {{"keys", "integer[]",
          "entity keys (MAP offsets, as entity_query gives)", false},
         {"key", "integer", "one entity key, in place of keys", false},
         {"field", "string", "the row's label or field (entity_get lists them)",
          true},
         {"value", "integer",
          "the value (a choice row also takes its label as a string; a bool "
          "row 0 or 1)",
          true},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return set(a); });
}

McpResult McpEntityTools::query(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const formats::MapFile& map = session_.doc()->map(layer);

    // The Outliner's search words: the text, type:N, act:N, @key.
    std::vector<std::string> search;
    if (const std::optional<std::string> text_value = opt_text(a, "text")) {
        search.push_back(*text_value);
    }
    add_word(search, "type:", opt_int(a, "type"));
    add_word(search, "act:", opt_int(a, "act"));
    add_word(search, "@", opt_int(a, "key"));
    OutlinerFilter filter;
    filter.set_text(joined(search, " "));
    for (const std::string& word : words(a, "kinds")) {
        const std::optional<EntityKind> kind = parse_entity_kind(word);
        if (!kind) {
            throw std::runtime_error(
                "kind " + word +
                ": prop, actor, light, robot, pickup, sprite or "
                "marker");
        }
        filter.kinds().insert(*kind);
    }

    const int min_x = opt_int(a, "minX").value_or(INT_MIN);
    const int max_x = opt_int(a, "maxX").value_or(INT_MAX);
    const int min_z = opt_int(a, "minZ").value_or(INT_MIN);
    const int max_z = opt_int(a, "maxZ").value_or(INT_MAX);
    std::vector<const formats::MapEntity*> matched;
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.x < min_x || entity.x > max_x || entity.z < min_z ||
            entity.z > max_z) {
            continue;
        }
        if (!filter.matches(map, entity)) {
            continue;
        }
        matched.push_back(&entity);
    }
    std::sort(matched.begin(), matched.end(),
              [](const formats::MapEntity* aEntity,
                 const formats::MapEntity* bEntity) {
                  return aEntity->file_offset < bEntity->file_offset;
              });

    const int limit = std::max(0, opt_int(a, "limit").value_or(200));
    const bool truncated = static_cast<int>(matched.size()) > limit;
    JsonItem entities = JsonItem::new_array();
    for (int i = 0; i < static_cast<int>(matched.size()) && i < limit; ++i) {
        entities.add(entity_json(map, *matched[static_cast<std::size_t>(i)]));
    }

    JsonItem result = JsonItem::new_object();
    result.add("instance", *shown_.instance());
    result.add("layer", layer);
    result.add("of", static_cast<int>(map.entities().size()));
    result.add("matched", static_cast<int>(matched.size()));
    result.add("truncated", truncated);
    result.add("entities", std::move(entities));
    return McpResult::json(std::move(result));
}

McpResult McpEntityTools::get(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const formats::MapFile& map = session_.doc()->map(layer);
    const formats::MapEntity& entity = entity_or_throw(map, integer(a, "key"));

    JsonItem sections = JsonItem::new_array();
    for (const DetailSection& section :
         details_of(map, std::vector<formats::MapEntity>{entity})) {
        JsonItem group = JsonItem::new_object();
        group.add("title", section.title);
        JsonItem rows = JsonItem::new_array();
        for (const DetailRow& row : section.rows) {
            rows.add(row_json(row));
        }
        group.add("rows", std::move(rows));
        sections.add(std::move(group));
    }

    JsonItem properties = JsonItem::new_array();
    for (const PropertyRow& row : session_.world()->properties(
             OutlinerItem{*shown_.instance(), entity.file_offset})) {
        JsonItem property = JsonItem::new_object();
        property.add("name", row.first);
        property.add("value", row.second);
        properties.add(std::move(property));
    }

    JsonItem result = JsonItem::new_object();
    result.add("entity", entity_json(map, entity));
    result.add("sections", std::move(sections));
    result.add("properties", std::move(properties));
    return McpResult::json(std::move(result));
}

McpResult McpEntityTools::set(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const formats::MapFile& map = session_.doc()->map(layer);
    const std::vector<int> wanted = keys(a);
    std::vector<formats::MapEntity> entities;
    for (const int key : wanted) {
        entities.push_back(entity_or_throw(map, key));
    }

    std::vector<DetailRow> rows;
    std::vector<std::string> labels;
    for (const DetailSection& section : details_of(map, entities)) {
        for (const DetailRow& row : section.rows) {
            if (!row.read_only()) {
                rows.push_back(row);
                labels.push_back(row.label);
            }
        }
    }

    const std::string name = text(a, "field");
    const DetailRow* found = nullptr;
    for (const DetailRow& row : rows) {
        if (iequals(row.label, name)) {
            found = &row;
            break;
        }
    }
    if (found == nullptr) {
        for (const DetailRow& row : rows) {
            if (row.field && iequals(*row.field, name)) {
                found = &row;
                break;
            }
        }
    }
    if (found == nullptr) {
        throw std::runtime_error("No editable row " + name + ": " +
                                 joined(labels, ", "));
    }
    const DetailRow row = *found;

    // A number, a bool, or a choice's label (C#'s RowValue).
    const JsonItem& value = a.member("value");
    int wanted_value = 0;
    if (value.kind() == retroeng::JsonKind::True ||
        value.kind() == retroeng::JsonKind::False) {
        wanted_value = value.as_bool() ? 1 : 0;
    } else {
        std::string label;
        if (!value.try_string(label)) {
            wanted_value = value.as_int();
        } else {
            const DetailChoice* exact = nullptr;
            for (const DetailChoice& choice : row.choices) {
                if (iequals(choice.label, label)) {
                    exact = &choice;
                    break;
                }
            }
            if (exact == nullptr) {
                for (const DetailChoice& choice : row.choices) {
                    if (contains_ci(choice.label, label)) {
                        exact = &choice;
                        break;
                    }
                }
            }
            if (exact == nullptr) {
                throw std::runtime_error(row.label + ": no choice \"" + label +
                                         "\"");
            }
            wanted_value = exact->value;
        }
    }

    return calls_.edited([this, layer, wanted, row, wanted_value]() {
        EntityDetails::set(*session_.doc(), layer, wanted, row, wanted_value);
        const formats::MapFile& after = session_.doc()->map(layer);
        JsonItem entities = JsonItem::new_array();
        for (const int key : wanted) {
            entities.add(entity_json(after, entity_or_throw(after, key)));
        }
        JsonItem item = JsonItem::new_object();
        item.add("entities", std::move(entities));
        return item;
    });
}

std::vector<DetailSection> McpEntityTools::details_of(
    const formats::MapFile& map, const std::vector<formats::MapEntity>& list) {
    std::vector<DetailChoice> choices;
    if (TableGrid* const robots = assets_.robot_grid()) {
        choices = RobotTypeEdits::choices(*robots);
    }
    return EntityDetails::of(map, list, choices);
}

}  // namespace skynet::editor
