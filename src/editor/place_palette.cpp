#include "editor/place_palette.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "data/game_tables.h"
#include "data/mod_robots.h"
#include "editor/edit_document.h"
#include "editor/editor_world.h"
#include "editor/robot_table_source.h"
#include "gameplay/campaign/pickup_table.h"
#include "net/dm_arena.h"

namespace skynet::editor {
namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;

struct SpecialMarker {
    int type;
    const char* label;
};

const SpecialMarker special_markers[] = {
    {0, "Player start (arrival set 0)"},
    {1, "Player start facing"},
    {3, "HK altitude ceiling"},
    {4, "Radiation source"},
    {6, "Map type / music"},
    {7, "Compass north"},
    {8, "Background radiation"},
    {30, "Border box 30"},
    {31, "Border box 31"},
    {32, "Border box 32"},
    {33, "Border box 33"},
    {100, "Deathmatch item spot"},
    {101, "Deathmatch jeep"},
    {102, "Deathmatch HK"},
    {103, "Water level"},
    {104, "Water level (second)"},
    {105, "Path loop"},
};

std::map<std::string, int> fields(
    std::initializer_list<std::pair<const char*, int>> list) {
    std::map<std::string, int> made;
    for (const auto& [key, value] : list) {
        made[key] = value;
    }
    return made;
}

std::optional<int> decimal_number(const std::string& text) {
    if (text.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0' || value < 0 ||
        value > std::numeric_limits<int>::max()) {
        return std::nullopt;
    }
    return static_cast<int>(value);
}

std::string padded3(int value) {
    std::ostringstream out;
    out.width(3);
    out << value;
    return out.str();
}

std::string replace_all(std::string text, const std::string& from,
                        const std::string& to) {
    if (from.empty()) {
        return text;
    }
    std::size_t at = 0;
    while ((at = text.find(from, at)) != std::string::npos) {
        text.replace(at, from.size(), to);
        at += to.size();
    }
    return text;
}

std::vector<PlaceItem> marker_items(
    const MapFile& map, const std::vector<std::pair<int, std::string>>& list) {
    std::vector<PlaceItem> items;
    for (const auto& [type, label] : list) {
        items.push_back(PlaceItem{
            PlaceKind::Marker, padded3(type) + " " + label,
            PlacePalette::template_fields(
                map, 3,
                [type = type](const MapEntity& e) {
                    return e.is_marker() && e.marker_type == type;
                },
                fields({{"sprite", PlacePalette::marker | type}})),
            std::nullopt});
    }
    return items;
}

}  // namespace

int PlaceItem::lift() const {
    const auto found = fields.find("variant");
    if (found == fields.end()) {
        return 0;
    }
    switch (found->second) {
        case 3: return 0x10;
        case 2: return 64;
        default: return 0;
    }
}

std::vector<PlaceItem> PlacePalette::items(PlaceKind kind,
                                           const MapFile& map,
                                           bool deathmatch) {
    switch (kind) {
        case PlaceKind::Prop: return props(map);
        case PlaceKind::Robot: return robots();
        case PlaceKind::Pickup: return pickups(map);
        case PlaceKind::Marker:
            return deathmatch ? deathmatch_markers(map) : markers(map);
        case PlaceKind::Sprite: return sprites(map);
        default: return lights(map);
    }
}

std::optional<PlaceItem> PlacePalette::from_asset(const std::string& kind,
                                                  const std::string& id,
                                                  const MapFile& map) {
    if (kind == models_kind) {
        return model(map, id);
    }
    if (kind == robots_kind) {
        const std::optional<int> type = decimal_number(id);
        if (!type) {
            return std::nullopt;
        }
        for (const PlaceItem& item : robots()) {
            if (item.fields.at("enemy") == *type) {
                return item;
            }
        }
        return std::nullopt;
    }
    if (kind == sprites_kind) {
        if (const std::optional<int> index = sprite_index(id)) {
            return sprite(map, *index);
        }
    }
    return std::nullopt;
}

PlaceItem PlacePalette::model(const MapFile& map, const std::string& name) {
    const std::vector<std::string>& names = map.names();
    int slot = -1;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i].size() == name.size() &&
            std::equal(names[i].begin(), names[i].end(), name.begin(),
                       [](char a, char b) {
                           return std::tolower(static_cast<unsigned char>(a)) ==
                                  std::tolower(static_cast<unsigned char>(b));
                       })) {
            slot = static_cast<int>(i);
            break;
        }
    }
    if (slot >= 0) {
        return PlaceItem{PlaceKind::Prop, names[slot],
                         fields({{"variant", 1}, {"nameIndex", slot}}),
                         std::nullopt};
    }
    return PlaceItem{PlaceKind::Prop, name + "  (new to the map)",
                     fields({{"variant", 1}}), name};
}

std::optional<int> PlacePalette::sprite_index(const std::string& id) {
    const std::size_t slash = id.find('/');
    if (slash == std::string::npos || id.find('/', slash + 1) != std::string::npos) {
        return std::nullopt;
    }
    const std::string bank_text = id.substr(0, slash);
    const std::string record_text = id.substr(slash + 1);
    if (bank_text.empty() || record_text.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const long bank = std::strtol(bank_text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0' || bank < 0) {
        return std::nullopt;
    }
    const long record = std::strtol(record_text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0' || record < 0 || record >= 0x80) {
        return std::nullopt;
    }
    return static_cast<int>(bank) << 7 | static_cast<int>(record);
}

PlaceItem PlacePalette::sprite(const MapFile& map, int index) {
    if (const auto items_table = campaign::PickupTable::items();
        items_table && items_table->count(index) != 0) {
        for (const PlaceItem& pickup : pickups(map)) {
            const auto found = pickup.fields.find("sprite");
            if (found != pickup.fields.end() && found->second == index) {
                return pickup;
            }
        }
    }
    return PlaceItem{
        PlaceKind::Sprite,
        "sprite " + std::to_string(index >> 7) + "/" +
            std::to_string(index & 0x7F),
        template_fields(
            map, 3,
            [index](const MapEntity& e) {
                return !e.is_marker() && e.sprite_index == index;
            },
            fields({{"sprite", index}})),
        std::nullopt};
}

std::vector<PlaceItem> PlacePalette::sprites(const MapFile& map) {
    std::set<int> indices;
    for (const MapEntity& e : map.entities()) {
        if (EditorWorld::kind_of(e) == EntityKind::Sprite &&
            e.sprite_index >= 0) {
            indices.insert(e.sprite_index);
        }
    }
    std::vector<PlaceItem> items;
    for (const int index : indices) {
        items.push_back(sprite(map, index));
    }
    return items;
}

std::vector<PlaceItem> PlacePalette::props(const MapFile& map) {
    std::set<int> used;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::Mesh && !e.is_actor() &&
            e.name_index >= 0) {
            used.insert(e.name_index);
        }
    }
    for (const auto& [index, definition] : map.defaults()) {
        (void)definition;
        used.insert(index);
    }

    std::vector<PlaceItem> items;
    const std::vector<std::string>& names = map.names();
    for (const int index : used) {
        if (index < 0 || static_cast<std::size_t>(index) >= names.size() ||
            names[static_cast<std::size_t>(index)].empty()) {
            continue;
        }
        std::string label = names[static_cast<std::size_t>(index)];
        const auto found = map.defaults().find(index);
        if (found != map.defaults().end()) {
            const formats::MapDefault& d = found->second;
            const int act = d.link ? d.link->act_type : 0;
            if (d.hit_points > 0 || act > 0) {
                label += "  (hp " + std::to_string(d.hit_points) + ", act " +
                         std::to_string(act) + ")";
            }
        }
        items.push_back(PlaceItem{PlaceKind::Prop, std::move(label),
                                  fields({{"variant", 1}, {"nameIndex", index}}),
                                  std::nullopt});
    }
    std::sort(items.begin(), items.end(),
              [](const PlaceItem& a, const PlaceItem& b) {
                  return a.label < b.label;
              });
    return items;
}

std::vector<PlaceItem> PlacePalette::robots() {
    std::vector<PlaceItem> items;
    const auto ais = data::GameTables::ais();
    if (!ais) {
        return items;
    }
    for (const formats::EnemyType& type : ais->types()) {
        if (type.name.empty() || type.index > data::ModRobots::max_type) {
            continue;
        }
        std::string label = padded3(type.index) + " " + type.name +
                            "  (" + RobotTableSource::state_name(type.state) +
                            ", hp " + std::to_string(type.hit_points);
        if (type.fire) {
            label += ", armed";
        }
        label += ")";
        items.push_back(
            PlaceItem{PlaceKind::Robot, std::move(label),
                      fields({{"variant", 3},
                              {"sprite", marker | 2},
                              {"enemy", type.index}}),
                      std::nullopt});
    }
    return items;
}

std::map<std::string, int> PlacePalette::template_fields(
    const MapFile& map, int variant,
    const std::function<bool(const MapEntity&)>& match,
    const std::map<std::string, int>& given) {
    std::map<std::string, int> f = given;
    f["variant"] = variant;
    for (const MapEntity& t : map.entities()) {
        if (static_cast<int>(t.variant()) != variant || !match(t)) {
            continue;
        }
        f["state"] = t.state_byte;
        if (variant == 3) {
            f["param16"] = t.param16;
            f["param8"] = t.param8;
            if (!t.is_marker()) {
                f["act"] = t.act_type;
            }
        } else {
            f["act"] = t.act_type;
            f["light"] = t.light_intensity;
            f["lightEnable"] = t.light_enable;
        }
        break;
    }
    return f;
}

std::vector<PlaceItem> PlacePalette::pickups(const MapFile& map) {
    std::vector<PlaceItem> items;
    const auto table = campaign::PickupTable::items();
    if (!table) {
        return items;
    }
    for (const auto& [index, item] : *table) {
        items.push_back(PlaceItem{
            PlaceKind::Pickup,
            replace_all(item.message_key, "Str_", "") + "  (" +
                std::to_string(index >> 7) + "/" +
                std::to_string(index & 0x7F) + ")",
            template_fields(
                map, 3,
                [index = index](const MapEntity& e) { return e.sprite_index == index; },
                fields({{"sprite", index}})),
            std::nullopt});
    }
    return items;
}

std::vector<PlaceItem> PlacePalette::deathmatch_markers(const MapFile& map) {
    std::vector<std::pair<int, std::string>> list;
    for (const int set : net::DmArena::spawn_sets) {
        list.emplace_back(set, "Deathmatch spawn (set " + std::to_string(set) +
                                   ")");
        list.emplace_back(set + 1, "Deathmatch spawn facing (set " +
                                       std::to_string(set) + ")");
    }
    list.emplace_back(net::DmArena::item_marker,
                      "Deathmatch item spot");
    list.emplace_back(net::DmArena::jeep_marker, "Deathmatch jeep");
    list.emplace_back(net::DmArena::hk_marker, "Deathmatch HK");
    for (const SpecialMarker& special : special_markers) {
        const bool present =
            std::any_of(list.begin(), list.end(), [&](const auto& item) {
                return item.first == special.type;
            });
        if (!present) {
            list.emplace_back(special.type, special.label);
        }
    }
    return marker_items(map, list);
}

std::string PlacePalette::marker_name(int type) {
    for (const SpecialMarker& special : special_markers) {
        if (special.type == type) {
            return special.label;
        }
    }

    // The arrival sets: position N (even), facing N + 1; 30-33 are borders.
    constexpr int first_set = 10;
    constexpr int last_set = 98;
    const bool border = type >= 30 && type < 40;
    if (type < first_set || type > last_set + 1 || border) {
        return {};
    }
    const int set = type & ~1;
    return "Arrival set " + std::to_string(set) +
           (type == set ? "" : " facing");
}

std::vector<PlaceItem> PlacePalette::markers(const MapFile& map) {
    std::vector<std::pair<int, std::string>> list;
    for (const SpecialMarker& special : special_markers) {
        list.emplace_back(special.type, special.label);
    }

    // The arrival sets: position N, facing N + 1, for every set an exit sends
    // the player to or a marker holds, and the next free one.
    std::set<int> sets;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::Sprite && !e.is_marker() &&
            e.act_type == 0xF0) {
            const int n = e.param8;
            if (n >= 10 && n < 99) {
                sets.insert(n);
            }
        } else if (e.is_marker() &&
                   ((e.marker_type >= 10 && e.marker_type < 30) ||
                    (e.marker_type >= 40 && e.marker_type < 99))) {
            const int n = e.marker_type & ~1;
            if (n > 0 && n >= 10 && n < 99) {
                sets.insert(n);
            }
        }
    }
    int free = 0;
    for (int n = 5; n < 50; ++n) {
        const int value = n * 2;
        if (sets.count(value) == 0 && (value < 30 || value >= 40)) {
            free = value;
            break;
        }
    }
    if (free > 0) {
        sets.insert(free);
    }

    for (const int n : sets) {
        list.emplace_back(n, "Arrival set " + std::to_string(n) +
                                 (n == free ? " (new)" : ""));
        list.emplace_back(n + 1,
                          "Arrival set " + std::to_string(n) + " facing");
    }
    return marker_items(map, list);
}

std::vector<PlaceItem> PlacePalette::lights(const MapFile& map) {
    std::vector<int> levels;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::Light) {
            levels.push_back(e.light_intensity);
        }
    }
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
    if (levels.empty()) {
        return {PlaceItem{PlaceKind::Light, "Light 200",
                          fields({{"variant", 2},
                                  {"light", 200},
                                  {"lightEnable", 1}}),
                          std::nullopt}};
    }

    std::vector<PlaceItem> items;
    for (const int level : levels) {
        items.push_back(PlaceItem{
            PlaceKind::Light, "Light " + std::to_string(level),
            template_fields(
                map, 2,
                [level](const MapEntity& e) {
                    return e.light_intensity == level;
                },
                fields({{"light", level}})),
            std::nullopt});
    }
    return items;
}

DosPosition PlacePalette::dos_position(const PlaceItem& item,
                                       const retroeng::Vec3& feet) {
    return DosPosition{
        static_cast<int>(std::lround(feet.x)),
        static_cast<int>(std::lround(-feet.y)) - item.lift(),
        static_cast<int>(std::lround(-feet.z))};
}

int PlacePalette::place(EditDocument& doc, const std::string& layer,
                        const PlaceItem& item, const retroeng::Vec3& feet) {
    const DosPosition at = dos_position(item, feet);
    std::map<std::string, int> f = item.fields;
    f["x"] = at.x;
    f["y"] = at.y;
    f["z"] = at.z;
    return doc.add_entity(layer, f, item.name);
}

int PlacePalette::duplicate(EditDocument& doc, const std::string& layer,
                            int key) {
    const MapEntity* e = doc.map(layer).try_get_entity_at(key);
    if (e == nullptr) {
        throw mods::MapLayerException(
            "duplicate " + std::to_string(key) +
            ": the map has no entity under that key");
    }
    std::map<std::string, int> f = fields_of(*e);
    f["x"] = e->x + duplicate_offset;
    return doc.add_entity(layer, f);
}

std::map<std::string, int> PlacePalette::fields_of(const MapEntity& e) {
    std::map<std::string, int> f = {
        {"variant", static_cast<int>(e.variant())},
        {"x", e.x},
        {"y", e.y},
        {"z", e.z},
    };
    switch (e.variant()) {
        case MapEntityVariant::Mesh:
            f["actor"] = e.is_actor() ? 1 : 0;
            f["pitch"] = e.pitch;
            f["yaw"] = e.yaw;
            f["roll"] = e.roll;
            f["nameIndex"] = e.name_index;
            if (!e.uses_defaults) {
                f["hitPoints"] = e.hit_points;
                f["state"] = e.state_byte;
                if (e.link) {
                    f["act"] = e.link->act_type;
                    f["next"] = e.link->next;
                    f["destroyType"] = e.link->destroy_type;
                    f["destroyParam"] = e.link->destroy_param;
                }
            }
            break;
        case MapEntityVariant::Light:
            f["light"] = e.light_intensity;
            f["lightEnable"] = e.light_enable;
            f["state"] = e.state_byte;
            f["act"] = e.act_type;
            f["next"] = e.link_next;
            break;
        default:
            f["sprite"] = e.sprite_index;
            f["state"] = e.state_byte;
            f["next"] = e.link_next;
            f["param16"] = e.param16;
            f["param8"] = e.param8;
            if (e.is_marker()) {
                f["enemy"] = std::max(e.enemy_type, 0);
                f["convoy"] = e.convoy ? 1 : 0;
            } else {
                f["act"] = e.act_type;
            }
            break;
    }
    return f;
}

}  // namespace skynet::editor
