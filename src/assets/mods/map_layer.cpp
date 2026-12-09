#include "assets/mods/map_layer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <memory>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/mod_robots.h"
#include "formats/game_data.h"

namespace skynet::mods {

namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;
using formats::MapLinkRecord;

/// A DOS marker's robot type: the low 7 bits of its sub-record byte 10.
constexpr int dos_enemy_mask = 0x7F;

bool is_bool_field(std::string_view name) {
    return name == "actor" || name == "convoy";
}

bool is_field(std::string_view name) {
    const std::vector<std::string>& fields = MapLayer::field_names();
    return std::find(fields.begin(), fields.end(), name) != fields.end();
}

bool same_link(const std::optional<MapLinkRecord>& a,
               const std::optional<MapLinkRecord>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    if (!a) {
        return true;
    }
    return a->offset == b->offset && a->destroy_type == b->destroy_type &&
           a->destroy_param == b->destroy_param && a->unknown3 == b->unknown3 &&
           a->next == b->next && a->act_type == b->act_type;
}

/// MAP.NNN's number, as MissionFile::MapOf: exactly seven characters, "MAP."
/// and three decimal digits.
int map_of(std::string_view name) {
    if (name.size() != 7 || name.substr(0, 4) != "MAP.") {
        return -1;
    }
    int value = 0;
    for (std::size_t i = 4; i < 7; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return -1;
        }
        value = value * 10 + (name[i] - '0');
    }
    return value;
}

std::string d3(int value) {
    std::string text = std::to_string(value);
    while (text.size() < 3) {
        text.insert(text.begin(), '0');
    }
    return text;
}

const char* op_name(MapEditOp op) {
    switch (op) {
        case MapEditOp::Set:
            return "set";
        case MapEditOp::Add:
            return "add";
        case MapEditOp::Delete:
            return "delete";
    }
    return "set";
}

int cell_of(int dos) {
    return static_cast<int>(
        std::floor(static_cast<double>(dos) /
                   static_cast<double>(formats::MapFile::cell_size)));
}

}  // namespace

const std::vector<std::string>& MapLayer::field_names() {
    static const std::vector<std::string> fields{
        "x",       "y",           "z",           "pitch",
        "yaw",     "roll",        "variant",     "flags",
        "actor",   "nameIndex",   "hitPoints",   "state",
        "act",     "next",        "destroyType", "destroyParam",
        "light",   "lightEnable", "sprite",      "enemy",
        "convoy",  "param16",     "param8",      "cellX",
        "cellZ",
    };
    return fields;
}

MapLayer::MapLayer(std::string base, std::vector<MapEdit> edits,
                   std::vector<std::string> names)
    : base_(std::move(base)), edits_(std::move(edits)), names_(std::move(names)) {}

std::string MapLayer::path_of(std::string_view layer) {
    return "maps/" + std::string(layer) + ".layer.json";
}

bool MapLayer::is_layer_name(std::string_view layer) {
    if (layer.empty() || layer.size() > 64 ||
        layer.find("..") != std::string_view::npos) {
        return false;
    }
    for (char c : layer) {
        const bool ok = std::isalnum(static_cast<unsigned char>(c)) != 0 ||
                        c == '.' || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

MapLayer MapLayer::parse(formats::ByteSpan utf8) {
    using retroeng::JsonDataException;
    using retroeng::JsonItem;
    try {
        const JsonItem root_value =
            JsonItem::parse(std::string_view(
                reinterpret_cast<const char*>(utf8.data), utf8.size));
        const JsonItem& root = root_value.as_object();
        if (root.member("format").as_string() != format_name) {
            throw root.member("format").error(
                std::string("expected \"") + format_name + "\"");
        }
        if (root.member("version").as_int() != version) {
            throw root.member("version").error(
                "version " + std::to_string(version) +
                " is the one this build reads");
        }
        const std::string base_map = root.member("base").as_string();
        if (map_of(base_map) < 0) {
            throw root.member("base").error("expected MAP.NNN");
        }

        std::vector<MapEdit> edits;
        if (const JsonItem* list = root.opt("edits")) {
            edits = list->to_array(
                [](const JsonItem& item) { return read_edit(item); });
        }
        std::vector<std::string> names;
        if (const JsonItem* list = root.opt("names")) {
            names = list->to_array(
                [](const JsonItem& item) { return item.as_string(); });
        }
        for (const retroeng::JsonMember& member : root.members()) {
            const std::string& key = member.first;
            if (key != "format" && key != "version" && key != "base" &&
                key != "edits" && key != "names") {
                throw member.second->error("\"" + key +
                                           "\" is not a layer member");
            }
        }

        return MapLayer(base_map, std::move(edits), std::move(names));
    } catch (const JsonDataException& e) {
        throw MapLayerException(e.what());
    }
}

MapEdit MapLayer::read_edit(const retroeng::JsonItem& item) {
    using retroeng::JsonItem;
    using retroeng::JsonKind;
    const JsonItem& object = item.as_object();

    MapEditOp op = MapEditOp::Set;
    const std::string op_name_text = object.member("op").as_string();
    if (op_name_text == "set") {
        op = MapEditOp::Set;
    } else if (op_name_text == "add") {
        op = MapEditOp::Add;
    } else if (op_name_text == "delete") {
        op = MapEditOp::Delete;
    } else {
        throw object.member("op").error("expected set, add or delete");
    }

    MapEdit edit;
    edit.op = op;
    edit.key = object.member("key").as_int(1, std::numeric_limits<int>::max());
    for (const retroeng::JsonMember& member : object.members()) {
        const std::string& key = member.first;
        const JsonItem& value = *member.second;
        if (key == "op" || key == "key") {
            continue;
        }
        if (op == MapEditOp::Delete) {
            throw value.error("a delete takes only op and key");
        }
        if (key == "name") {
            edit.name = value.as_string();
        } else if (!is_field(key)) {
            throw value.error("\"" + key + "\" is not an entity field");
        } else {
            edit.fields[key] =
                is_bool_field(key) && (value.kind() == JsonKind::True ||
                                       value.kind() == JsonKind::False)
                    ? (value.as_bool() ? 1 : 0)
                    : value.as_int();
        }
    }

    if (op == MapEditOp::Add && edit.fields.find("variant") == edit.fields.end() &&
        edit.fields.find("flags") == edit.fields.end()) {
        throw object.error("an add needs a variant (1 mesh, 2 light, 3 sprite)");
    }

    return edit;
}

std::vector<std::uint8_t> MapLayer::to_bytes() const {
    using retroeng::JsonItem;
    using retroeng::JsonWriter;

    JsonItem root = JsonItem::new_object();
    root.add("format", format_name);
    root.add("version", version);
    root.add("base", base_);

    JsonItem edits = JsonItem::new_array();
    for (const MapEdit& edit : edits_) {
        JsonItem object = JsonItem::new_object();
        object.add("op", op_name(edit.op));
        object.add("key", edit.key);
        for (const std::string& field : field_names()) {
            const auto found = edit.fields.find(field);
            if (found == edit.fields.end()) {
                continue;
            }
            if (is_bool_field(field)) {
                object.add(field, JsonItem::boolean(found->second != 0));
            } else {
                object.add(field, found->second);
            }
        }
        if (edit.name) {
            object.add("name", *edit.name);
        }
        edits.add(object);
    }
    root.add("edits", edits);

    JsonItem names = JsonItem::new_array();
    for (const std::string& name : names_) {
        names.add(name);
    }
    root.add("names", names);

    JsonWriter writer(true, "\n");
    root.write_to(writer);
    std::string text = writer.take_text();
    text.push_back('\n');
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

MapFile MapLayer::apply(int number, const MapFile& map) const {
    if (map_of(base_) != number) {
        throw MapLayerException("the layer's base is " + base_ + ", not MAP." +
                                d3(number));
    }
    if (is_empty()) {
        return map;
    }

    std::vector<std::string> names = map.names();
    names.insert(names.end(), names_.begin(), names_.end());
    std::vector<int> order;
    order.reserve(map.entities().size());
    std::map<int, MapEntity> by_key;
    for (const MapEntity& entity : map.entities()) {
        order.push_back(entity.file_offset);
        by_key[entity.file_offset] = entity;
    }

    for (const MapEdit& edit : edits_) {
        const std::string at = std::string(op_name(edit.op)) + " " +
                               std::to_string(edit.key);
        switch (edit.op) {
            case MapEditOp::Delete: {
                if (by_key.erase(edit.key) == 0) {
                    throw MapLayerException(
                        at + ": the map has no entity under that key");
                }
                const auto found = std::find(order.begin(), order.end(),
                                             edit.key);
                if (found != order.end()) {
                    order.erase(found);
                }
                break;
            }
            case MapEditOp::Set: {
                const auto found = by_key.find(edit.key);
                if (found == by_key.end()) {
                    throw MapLayerException(
                        at + ": the map has no entity under that key");
                }
                found->second = edited(found->second, edit, names, at);
                break;
            }
            case MapEditOp::Add: {
                if (edit.key < MapFile::first_added_key) {
                    throw MapLayerException(
                        at + ": an added entity's key is " +
                        std::to_string(MapFile::first_added_key) + " or more");
                }
                if (by_key.find(edit.key) != by_key.end()) {
                    throw MapLayerException(at + ": the key is taken");
                }
                MapEntity fresh;
                fresh.file_offset = edit.key;
                fresh.flags = 0;
                by_key[edit.key] =
                    with_defaults(map, edited(fresh, edit, names, at), edit);
                order.push_back(edit.key);
                break;
            }
        }
    }

    std::vector<MapEntity> entities;
    entities.reserve(order.size());
    for (int key : order) {
        entities.push_back(by_key[key]);
    }
    return map.with(entities, names);
}

MapEntity MapLayer::with_defaults(const MapFile& map, MapEntity entity,
                                  const MapEdit& edit) {
    static const std::vector<std::string> own{"hitPoints", "state",  "act",
                                              "next",      "destroyType",
                                              "destroyParam"};
    bool sets_own = false;
    for (const std::string& field : own) {
        if (edit.fields.find(field) != edit.fields.end()) {
            sets_own = true;
            break;
        }
    }
    const auto defaults = map.defaults().find(entity.name_index);
    if (entity.variant() != MapEntityVariant::Mesh || entity.is_actor() ||
        sets_own || defaults == map.defaults().end()) {
        return entity;
    }

    const formats::MapDefault& d = defaults->second;
    entity.hit_points = d.hit_points;
    entity.state_byte = d.state_byte;
    entity.link_offset = d.link_offset;
    entity.link = d.link;
    entity.act_type = d.link ? d.link->act_type : entity.act_type;
    entity.link_next = d.link ? d.link->next : entity.link_next;
    entity.uses_defaults = true;
    return entity;
}

MapEntity MapLayer::edited(const MapEntity& entity, const MapEdit& edit,
                           std::vector<std::string>& names,
                           const std::string& at) {
    const std::map<std::string, int>& f = edit.fields;
    const auto get = [&f](std::string_view key) -> std::optional<int> {
        const auto found = f.find(std::string(key));
        return found == f.end() ? std::nullopt
                                : std::optional<int>(found->second);
    };
    const auto byte = [&get, &at](std::string_view key, int now) -> int {
        if (const auto value = get(key)) {
            if (*value < 0 || *value > 255) {
                throw MapLayerException(at + ": " + std::string(key) + " " +
                                        std::to_string(*value) +
                                        " is not 0-255");
            }
            return *value;
        }
        return now;
    };
    const auto u16 = [&get, &at](std::string_view key, int now) -> int {
        if (const auto value = get(key)) {
            if (*value < 0 || *value > 0xFFFF) {
                throw MapLayerException(at + ": " + std::string(key) + " " +
                                        std::to_string(*value) +
                                        " is not 0-65535");
            }
            return *value;
        }
        return now;
    };

    int flags = byte("flags", entity.flags);
    if (const auto variant = get("variant")) {
        if (*variant < 1 || *variant > 3) {
            throw MapLayerException(at + ": variant " +
                                    std::to_string(*variant) +
                                    " is not 1-3");
        }
        flags = (flags & ~3) | *variant;
    }
    if (const auto actor = get("actor")) {
        flags = *actor != 0 ? flags | 0x40 : flags & ~0x40;
    }
    if ((flags & 0x08) != 0) {
        throw MapLayerException(
            at + ": flag 0x08 (a block DOS skips) is not an entity; delete it "
                 "instead");
    }

    const int x = get("x").value_or(entity.x);
    const int z = get("z").value_or(entity.z);
    int name_index = get("nameIndex").value_or(entity.name_index);
    if (edit.name) {
        const auto found =
            std::find(names.begin(), names.end(), *edit.name);
        if (found == names.end()) {
            names.push_back(*edit.name);
            name_index = static_cast<int>(names.size()) - 1;
        } else {
            name_index = static_cast<int>(found - names.begin());
        }
    }

    const auto sprite_field = get("sprite");
    const int sprite =
        sprite_field ? u16("sprite", *sprite_field) : entity.sprite_index;
    const bool marker = sprite >= 0 && (sprite >> 7) == MapFile::marker_bank;
    const auto enemy_field = get("enemy");
    const int enemy = enemy_field.value_or(entity.enemy_type);
    if (enemy > data::ModRobots::max_type) {
        throw MapLayerException(at + ": enemy " + std::to_string(enemy) +
                                " is not 0-" +
                                std::to_string(data::ModRobots::max_type));
    }

    // A mod robot's type (above DOS's 7-bit byte) is kept whole; the byte keeps
    // what it had.
    const bool mod_robot = enemy > dos_enemy_mask;
    const auto convoy_field = get("convoy");
    const bool convoy = convoy_field ? *convoy_field != 0 : entity.convoy;
    const int state = byte("state", entity.state_byte);
    const int next = get("next").value_or(entity.link_next);
    // A marker's sub-record byte 10 is both its robot type (and convoy bit) and
    // its act.
    const auto act_field = get("act");
    const int act =
        act_field
            ? byte("act", *act_field)
            : (marker && !mod_robot && (enemy_field || convoy_field)
                   ? (enemy & dos_enemy_mask) | (convoy ? 0x80 : 0)
                   : entity.act_type);
    std::optional<MapLinkRecord> link = entity.link;
    if ((flags & 3) == 1 &&
        (get("act") || get("next") || get("destroyType") ||
         get("destroyParam"))) {
        MapLinkRecord record = link.value_or(MapLinkRecord{});
        record.act_type = act;
        record.next = next;
        record.destroy_type = byte("destroyType", record.destroy_type);
        if (const auto destroy_param = get("destroyParam")) {
            if (*destroy_param < std::numeric_limits<std::int16_t>::min() ||
                *destroy_param > std::numeric_limits<std::int16_t>::max()) {
                throw MapLayerException(at + ": destroyParam " +
                                        std::to_string(*destroy_param) +
                                        " is not a 16-bit value");
            }
            record.destroy_param = *destroy_param;
        }
        link = record;
    }

    MapEntity out = entity;
    out.flags = static_cast<std::uint8_t>(flags);
    out.x = x;
    out.y = get("y").value_or(entity.y);
    out.z = z;
    out.cell_x = get("cellX").value_or(
        get("x") || edit.op == MapEditOp::Add ? cell_of(x) : entity.cell_x);
    out.cell_z = get("cellZ").value_or(
        get("z") || edit.op == MapEditOp::Add ? cell_of(z) : entity.cell_z);
    out.pitch = get("pitch").value_or(entity.pitch);
    out.yaw = get("yaw").value_or(entity.yaw);
    out.roll = get("roll").value_or(entity.roll);
    out.name_index = name_index;
    out.hit_points = u16("hitPoints", entity.hit_points);
    out.uses_defaults = entity.uses_defaults && !get("hitPoints") &&
                        !get("state") && same_link(link, entity.link);
    out.link = link;
    out.link_offset = link ? link->offset : entity.link_offset;
    const auto light_field = get("light");
    out.light_intensity = light_field ? u16("light", *light_field)
                                      : entity.light_intensity;
    out.light_enable = u16("lightEnable", entity.light_enable);
    out.sprite_index = sprite;
    out.marker_type = marker ? sprite & 0x7F : -1;
    out.enemy_type = marker ? (mod_robot ? enemy : enemy & dos_enemy_mask) : -1;
    out.convoy = marker && convoy;
    out.param16 = u16("param16", entity.param16);
    out.param8 = byte("param8", entity.param8);
    out.state_byte = state;
    out.link_next = next;
    out.act_type = act;
    return out;
}

// ---- MapLayers ---------------------------------------------------------------

std::optional<MapLayer> MapLayers::find(const retroeng::VirtualFileSystem* vfs,
                                        std::string_view layer) {
    if (vfs == nullptr || !MapLayer::is_layer_name(layer)) {
        return std::nullopt;
    }
    std::optional<std::vector<std::uint8_t>> bytes =
        vfs->try_read_all_bytes(MapLayer::path_of(layer));
    if (!bytes) {
        return std::nullopt;
    }
    try {
        return MapLayer::parse(formats::ByteSpan{*bytes});
    } catch (const MapLayerException& e) {
        throw MapLayerException(MapLayer::path_of(layer) + ": " + e.what());
    }
}

std::optional<std::vector<std::uint8_t>> MapLayers::edit_bytes(
    const retroeng::VirtualFileSystem* vfs, std::string_view layer) {
    if (vfs == nullptr || !MapLayer::is_layer_name(layer)) {
        return std::nullopt;
    }
    std::optional<std::vector<std::uint8_t>> bytes =
        vfs->try_read_all_bytes(MapLayer::path_of(layer));
    if (!bytes) {
        return std::nullopt;
    }
    return find(vfs, layer)->is_empty() ? std::nullopt : bytes;
}

MapFile MapLayers::resolve(const retroeng::VirtualFileSystem* vfs, int number,
                           std::string_view layer, const MapFile& map) {
    try {
        if (const auto found = find(vfs, layer)) {
            return found->apply(number, map);
        }
        return map;
    } catch (const MapLayerException& e) {
        retroeng::Log::warn("Mods", MapLayer::path_of(layer) + ": " + e.what() +
                                        "; MAP." + d3(number) +
                                        " plays as its DOS file");
        return map;
    }
}

int MapLayers::base_of(std::string_view layer,
                       const retroeng::VirtualFileSystem* vfs) {
    const int number = map_of(layer);
    if (number >= 0) {
        return number;
    }
    try {
        if (const auto found = find(vfs, layer)) {
            return map_of(found->base());
        }
    } catch (const MapLayerException&) {
        return -1;
    }
    return -1;
}

void MapLayers::install(const retroeng::VirtualFileSystem* vfs) {
    bool any = false;
    if (vfs != nullptr) {
        for (const std::string& path : vfs->enumerate("maps/")) {
            if (path.size() >= 11 &&
                retroeng::vfs_path::equals_ignore_case(
                    path.substr(path.size() - 11), ".layer.json")) {
                any = true;
                break;
            }
        }
    }
    if (!any) {
        formats::GameData::set_layer_resolver(nullptr);
        return;
    }
    formats::GameData::set_layer_resolver(
        [vfs](int number, const std::string& layer, const MapFile& map) {
            return resolve(vfs, number, layer, map);
        });
}

}  // namespace skynet::mods
