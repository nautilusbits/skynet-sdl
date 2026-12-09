#include "editor/mcp_entity_edits.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "retroeng/core/json.h"
#include "retroeng/core/math.h"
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
#include "editor/place_palette.h"
#include "editor/robot_type_edits.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/view_picker.h"

namespace skynet::editor {

namespace {

using mcp_args::flag;
using mcp_args::keys;
using mcp_args::opt_int;
using mcp_args::real;
using mcp_args::text;
using mcp_text::contains_ci;
using mcp_text::iequals;
using mcp_text::lower_ascii;
using mcp_text::trimmed;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

// An agent's DOS offset, kept far inside int: an entity's coordinate plus it
// cannot overflow (the map's own range check then refuses a wild one).
constexpr int max_offset = 1 << 24;

int offset_arg(const retroeng::JsonItem& a, std::string_view name,
               int fallback) {
    return std::clamp(mcp_args::opt_int(a, name).value_or(fallback),
                      -max_offset, max_offset);
}

bool parse_int_text(std::string_view text, int& value) {
    const std::string copy(text);
    char* end = nullptr;
    const long parsed = std::strtol(copy.c_str(), &end, 10);
    if (end == copy.c_str() || *end != '\0') {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

const char* place_kind_name(PlaceKind kind) {
    switch (kind) {
        case PlaceKind::Prop:
            return "Prop";
        case PlaceKind::Robot:
            return "Robot";
        case PlaceKind::Pickup:
            return "Pickup";
        case PlaceKind::Marker:
            return "Marker";
        case PlaceKind::Light:
            return "Light";
        case PlaceKind::Sprite:
            return "Sprite";
    }
    return "Prop";
}

std::optional<PlaceKind> parse_place_kind(std::string_view text) {
    const std::string name = lower_ascii(std::string(text));
    if (name == "prop")
        return PlaceKind::Prop;
    if (name == "robot")
        return PlaceKind::Robot;
    if (name == "pickup")
        return PlaceKind::Pickup;
    if (name == "marker")
        return PlaceKind::Marker;
    if (name == "light")
        return PlaceKind::Light;
    if (name == "sprite")
        return PlaceKind::Sprite;
    return std::nullopt;
}

/// The world floor point a place call names: x, y, z, or where entity "near"
/// stands (DOS dx, dz on).
retroeng::Vec3 place_feet(const JsonItem& a, const formats::MapFile& map) {
    const std::optional<int> near = opt_int(a, "near");
    if (!near) {
        return retroeng::Vec3{real(a, "x"), real(a, "y"), real(a, "z")};
    }
    const formats::MapEntity& entity = entity_or_throw(map, *near);
    const int dx = offset_arg(a, "dx", 0);
    const int dz = offset_arg(a, "dz", 0);
    return retroeng::Vec3{
        static_cast<float>(entity.x + dx),
        -static_cast<float>(
            entity.y + EntityArrange::lift(static_cast<int>(entity.variant()))),
        static_cast<float>(-(entity.z + dz))};
}

}  // namespace

McpEntityEdits::McpEntityEdits(EditorSession& session, ShownLevel& shown,
                               Selection& selection, MissionOpener& opener,
                               ViewPicker& picker, McpCalls& calls)
    : session_(session),
      shown_(shown),
      selection_(selection),
      opener_(opener),
      picker_(picker),
      calls_(calls) {}

void McpEntityEdits::add_to(McpRegistrar& to) {
    to.tool(
        "entity_place",
        "Puts a Place panel item down (prop, robot, pickup, marker, light, "
        "sprite) at a world floor point or beside an entity: one undo step; "
        "it is selected.",
        {{"kind", "string", "prop, robot, pickup, marker, light or sprite",
          true},
         {"item", "string",
          "the palette item: a part of its label (\"endo\", \"Player "
          "start\"), a robot's type number",
          true},
         {"x", "number", "world x", false},
         {"y", "number", "world y (the floor)", false},
         {"z", "number", "world z", false},
         {"near", "integer",
          "an entity key: put it where that one stands, in place of x, y, z",
          false},
         {"dx", "integer", "with near: DOS x offset", false},
         {"dz", "integer", "with near: DOS z offset", false},
         {"floor", "boolean",
          "snap down onto the floor under the point (shown level)", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return place(a); });

    to.tool("entity_delete", "Deletes entities: one undo step.",
            {{"keys", "integer[]",
              "entity keys (MAP offsets, as entity_query gives)", false},
             {"key", "integer", "one entity key, in place of keys", false},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return remove(a); });

    to.tool(
        "entity_duplicate",
        "Duplicates entities, moved by dx, dy, dz DOS units (default 64, 0, "
        "0): one undo step; the copies are selected.",
        {{"keys", "integer[]",
          "entity keys (MAP offsets, as entity_query gives)", false},
         {"key", "integer", "one entity key, in place of keys", false},
         {"dx", "integer", "DOS x offset", false},
         {"dy", "integer", "DOS y offset", false},
         {"dz", "integer", "DOS z offset", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return duplicate(a); });

    to.tool(
        "entity_move",
        "Moves entities by dx, dy, dz DOS units, or (x, y, z given) to that "
        "DOS position: one undo step.",
        {{"keys", "integer[]",
          "entity keys (MAP offsets, as entity_query gives)", false},
         {"key", "integer", "one entity key, in place of keys", false},
         {"dx", "integer", "DOS x offset", false},
         {"dy", "integer", "DOS y offset", false},
         {"dz", "integer", "DOS z offset", false},
         {"x", "integer", "DOS x to put each at", false},
         {"y", "integer", "DOS y", false},
         {"z", "integer", "DOS z", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return move(a); });

    to.tool("entity_drop",
            "Edit > Arrange > Drop to floor: puts entities of the shown level "
            "down onto the floor under them: one undo step.",
            {{"keys", "integer[]",
              "entity keys (MAP offsets, as entity_query gives)", false},
             {"key", "integer", "one entity key, in place of keys", false},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return drop(a); });

    to.tool("entity_select",
            "Selects entities in the view (the first primary) and flies the "
            "camera to the first.",
            {{"keys", "integer[]",
              "entity keys (MAP offsets, as entity_query gives)", false},
             {"key", "integer", "one entity key, in place of keys", false},
             {"fly", "boolean", "fly the camera there (default true)", false},
             {"instance", "string",
              "the mission instance (default the shown one; another is shown "
              "first)",
              false}},
            [this](const JsonItem& a) { return select(a); });
}

McpResult McpEntityEdits::place(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const formats::MapFile& map = session_.doc()->map(layer);

    const std::string kind_text = text(a, "kind");
    const std::optional<PlaceKind> kind = parse_place_kind(kind_text);
    if (!kind) {
        throw std::runtime_error(
            "kind " + kind_text +
            ": prop, robot, pickup, marker, light or sprite");
    }
    const std::vector<PlaceItem> items =
        PlacePalette::items(*kind, map, session_.arena_open());
    const std::string want = trimmed(text(a, "item"));
    const PlaceItem* found = nullptr;
    for (const PlaceItem& item : items) {
        if (iequals(trimmed(item.label), want)) {
            found = &item;
            break;
        }
    }
    int wanted_type = 0;
    if (found == nullptr && *kind == PlaceKind::Robot &&
        parse_int_text(want, wanted_type)) {
        for (const PlaceItem& item : items) {
            const auto enemy = item.fields.find("enemy");
            if (enemy != item.fields.end() && enemy->second == wanted_type) {
                found = &item;
                break;
            }
        }
    }
    if (found == nullptr) {
        for (const PlaceItem& item : items) {
            if (contains_ci(trimmed(item.label), want)) {
                found = &item;
                break;
            }
        }
    }
    if (found == nullptr) {
        throw std::runtime_error("Nothing in the " +
                                 std::string(place_kind_name(*kind)) +
                                 " palette matches \"" + want + "\"");
    }
    const PlaceItem item = *found;

    retroeng::Vec3 feet = place_feet(a, map);
    if (flag(a, "floor")) {
        const float floor = picker_.floor_at(feet, std::nullopt);
        if (!std::isnan(floor)) {
            feet.y = floor;
        }
    }

    int key = 0;
    McpResult result = calls_.edited([this, item, feet, layer, &key]() {
        key = PlacePalette::place(*session_.doc(), layer, item, feet);
        const formats::MapFile& after = session_.doc()->map(layer);
        JsonItem placed = JsonItem::new_object();
        placed.add("placed", trimmed(item.label));
        placed.add("entity", entity_json(after, entity_or_throw(after, key)));
        return placed;
    });
    selection_.select(OutlinerItem{*shown_.instance(), key});
    return result;
}

McpResult McpEntityEdits::remove(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const std::vector<int> wanted = keys(a);
    McpResult result = calls_.edited([this, layer, wanted]() {
        session_.doc()->group("Delete entities", [this, layer, wanted]() {
            for (const int key : wanted) {
                session_.doc()->delete_entity(layer, key);
            }
        });
        JsonItem deleted = JsonItem::new_array();
        for (const int key : wanted) {
            deleted.add(key);
        }
        JsonItem item = JsonItem::new_object();
        item.add("deleted", std::move(deleted));
        return item;
    });
    selection_.select(OutlinerItem{*shown_.instance(), -1});
    return result;
}

McpResult McpEntityEdits::duplicate(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const std::vector<int> wanted = keys(a);
    const int dx = offset_arg(a, "dx", PlacePalette::duplicate_offset);
    const int dy = offset_arg(a, "dy", 0);
    const int dz = offset_arg(a, "dz", 0);
    std::vector<int> copies;
    McpResult result =
        calls_.edited([this, layer, wanted, dx, dy, dz, &copies]() {
            copies = EntityClipboard::duplicate(*session_.doc(), layer, wanted,
                                                Position{dx, dy, dz});
            JsonItem list = JsonItem::new_array();
            for (const int key : copies) {
                list.add(key);
            }
            JsonItem item = JsonItem::new_object();
            item.add("copies", std::move(list));
            return item;
        });
    selection_.select_keys(copies);
    return result;
}

McpResult McpEntityEdits::move(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const formats::MapFile& map = session_.doc()->map(layer);
    const std::vector<int> wanted = keys(a);
    const int dx = offset_arg(a, "dx", 0);
    const int dy = offset_arg(a, "dy", 0);
    const int dz = offset_arg(a, "dz", 0);
    std::map<int, Position> target;
    for (const int key : wanted) {
        const formats::MapEntity& entity = entity_or_throw(map, key);
        target[key] = Position{opt_int(a, "x").value_or(entity.x + dx),
                               opt_int(a, "y").value_or(entity.y + dy),
                               opt_int(a, "z").value_or(entity.z + dz)};
    }
    return calls_.edited([this, layer, target, wanted]() {
        EntityArrange::move(*session_.doc(), layer, target);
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

McpResult McpEntityEdits::drop(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const std::vector<int> wanted = keys(a);
    bool moved = false;
    return calls_.edited([this, layer, wanted, &moved]() {
        moved = EntityArrange::drop(
            *session_.doc(), layer, wanted,
            [this](const formats::MapEntity& entity,
                   const retroeng::Vec3& feet) {
                const float floor = picker_.floor_at(feet, entity.file_offset);
                if (std::isnan(floor)) {
                    return std::optional<float>();
                }
                return std::optional<float>(floor);
            },
            [this](const formats::MapEntity& entity) {
                return picker_.foot_depth(entity);
            });
        const formats::MapFile& after = session_.doc()->map(layer);
        JsonItem entities = JsonItem::new_array();
        for (const int key : wanted) {
            entities.add(entity_json(after, entity_or_throw(after, key)));
        }
        JsonItem item = JsonItem::new_object();
        item.add("dropped", moved);
        item.add("entities", std::move(entities));
        return item;
    });
}

McpResult McpEntityEdits::select(const JsonItem& a) {
    const std::string layer = calls_.layer(a);
    const formats::MapFile& map = session_.doc()->map(layer);
    const std::vector<int> wanted = keys(a);
    for (const int key : wanted) {
        (void)entity_or_throw(map, key);
    }
    selection_.select_keys(wanted);
    const JsonItem* const fly = a.opt("fly");
    if (fly == nullptr || fly->as_bool()) {
        if (wanted.empty()) {
            throw std::runtime_error("No entity keys given");
        }
        opener_.fly_to(OutlinerItem{*shown_.instance(), wanted.front()});
    }
    JsonItem selected = JsonItem::new_array();
    for (const int key : wanted) {
        selected.add(key);
    }
    JsonItem result = JsonItem::new_object();
    result.add("selected", std::move(selected));
    result.add("instance", *shown_.instance());
    return McpResult::json(std::move(result));
}

}  // namespace skynet::editor
