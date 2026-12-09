#include "editor/editor_world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

#include "world/behaviour/behaviour_model.h"
#include "gameplay/campaign/pickup_table.h"
#include "assets/mods/sprite_models.h"
#include "editor/place_palette.h"

namespace skynet::editor {
namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;

std::string number(int value) { return std::to_string(value); }

std::string hex2(int value) {
    char text[8];
    std::snprintf(text, sizeof text, "0x%02X", value);
    return text;
}

std::string hex_key(int value) {
    std::ostringstream out;
    out << std::hex << std::uppercase << value;
    return out.str();
}

std::string rounded(float value) {
    return std::to_string(static_cast<long long>(std::lround(value)));
}

std::string yes_no(bool value) { return value ? "yes" : "no"; }

std::string link_text(const retroeng::WorldLink& link) {
    std::string text = "-> ";
    text += link.to ? *link.to : "-";
    if (link.back) {
        text += " (back)";
    }
    text += ", arrival " + number(link.arrival);
    return text;
}

}  // namespace

std::string kind_name(EntityKind kind) {
    switch (kind) {
        case EntityKind::Prop: return "Prop";
        case EntityKind::Actor: return "Actor";
        case EntityKind::Light: return "Light";
        case EntityKind::Robot: return "Robot";
        case EntityKind::Pickup: return "Pickup";
        case EntityKind::Sprite: return "Sprite";
        case EntityKind::Marker: return "Marker";
    }
    return "Prop";
}

const std::array<EntityKind, 7>& EditorWorld::kinds() {
    static const std::array<EntityKind, 7> all = {
        EntityKind::Prop,   EntityKind::Actor,  EntityKind::Light,
        EntityKind::Robot,  EntityKind::Pickup, EntityKind::Sprite,
        EntityKind::Marker};
    return all;
}

EditorWorld::EditorWorld(std::shared_ptr<const missions::MissionFile> mission,
                         MapLoader load_map)
    : mission_(std::move(mission)), load_map_(std::move(load_map)) {}

EditorWorld::Entry& EditorWorld::entry(const std::string& instance) {
    const auto found = maps_.find(instance);
    if (found != maps_.end()) {
        return found->second;
    }

    Entry made;
    const retroeng::WorldInstance* i = world().instance(instance);
    if (i != nullptr && load_map_) {
        made.map = load_map_(*i);
    }
    if (made.map) {
        for (const MapEntity& e : made.map->entities()) {
            made.kinds[kind_of(e)].push_back(e);
        }
        for (auto& [kind, list] : made.kinds) {
            (void)kind;
            std::sort(list.begin(), list.end(),
                      [](const MapEntity& a, const MapEntity& b) {
                          return a.file_offset < b.file_offset;
                      });
        }
    }
    return maps_.emplace(instance, std::move(made)).first->second;
}

const MapFile* EditorWorld::map(const std::string& instance) {
    Entry& at = entry(instance);
    return at.map ? &*at.map : nullptr;
}

void EditorWorld::invalidate(const std::optional<std::string>& layer) {
    std::vector<std::string> drop;
    for (const auto& [id, at] : maps_) {
        (void)at;
        if (!layer) {
            drop.push_back(id);
            continue;
        }
        const retroeng::WorldInstance* i = world().instance(id);
        if (i != nullptr && i->layer == *layer) {
            drop.push_back(id);
        }
    }
    for (const std::string& id : drop) {
        maps_.erase(id);
    }
}

const std::vector<MapEntity>& EditorWorld::entities(const std::string& instance,
                                                    EntityKind kind) {
    static const std::vector<MapEntity> none;
    const auto& found = entry(instance).kinds;
    const auto at = found.find(kind);
    return at != found.end() ? at->second : none;
}

EntityKind EditorWorld::kind_of(const MapEntity& e) {
    switch (e.variant()) {
        case MapEntityVariant::Mesh:
            return e.is_actor() ? EntityKind::Actor : EntityKind::Prop;
        case MapEntityVariant::Light:
            return EntityKind::Light;
        case MapEntityVariant::Sprite:
            if (e.is_marker()) {
                return e.marker_type == 2 && e.enemy_type >= 0 ? EntityKind::Robot
                                                              : EntityKind::Marker;
            }
            if (e.marker_type == -1) {
                const auto items = campaign::PickupTable::items();
                if (items && items->count(e.sprite_index) != 0) {
                    return EntityKind::Pickup;
                }
            }
            return EntityKind::Sprite;
        default:
            return EntityKind::Marker;
    }
}

std::string EditorWorld::label(const MapFile& map, const MapEntity& e) {
    switch (kind_of(e)) {
        case EntityKind::Prop:
        case EntityKind::Actor:
            return map.entity_name(e) + "  @" + number(e.file_offset);
        case EntityKind::Light:
            return "light " + number(e.light_intensity) + "  @" +
                   number(e.file_offset);
        case EntityKind::Robot:
            return "robot type " + number(e.enemy_type) +
                   (e.convoy ? " convoy" : "") + "  @" + number(e.file_offset);
        case EntityKind::Marker: {
            // Its name when it has one: "marker 1 Player start facing".
            const std::string name = PlacePalette::marker_name(e.marker_type);
            return "marker " + number(e.marker_type) +
                   (name.empty() ? "" : " " + name) + "  @" +
                   number(e.file_offset);
        }
        case EntityKind::Pickup: {
            std::string message = "pickup";
            const auto items = campaign::PickupTable::items();
            if (items) {
                const auto found = items->find(e.sprite_index);
                if (found != items->end()) {
                    message = found->second.message_key;
                }
            }
            return message + "  @" + number(e.file_offset);
        }
        default:
            return "sprite " + number(e.sprite_bank()) + "/" +
                   number(e.sprite_record()) + "  @" + number(e.file_offset);
    }
}

std::vector<PropertyRow> EditorWorld::properties(const OutlinerItem& item) {
    const retroeng::WorldInstance* instance = world().instance(item.instance);
    if (instance == nullptr) {
        return {PropertyRow{"instance", item.instance + " (not in the mission)"}};
    }

    if (item.is_instance()) {
        std::vector<PropertyRow> rows = {
            {"instance", instance->id},
            {"block", instance->block},
            {"layer", instance->layer},
            {"group", instance->group ? *instance->group : "-"},
            {"start", world().start().instance == instance->id
                          ? "yes (arrival " + number(world().start().arrival) + ")"
                          : "no"},
        };
        // Properties in ordinal key order (std::map already sorts).
        for (const auto& [key, value] : instance->properties) {
            rows.emplace_back("property " + key, value);
        }
        for (const retroeng::WorldLink& link : world().links()) {
            if (link.from == instance->id) {
                rows.emplace_back("link @" + number(link.source),
                                  link_text(link));
            }
        }
        if (const MapFile* file = map(instance->id)) {
            rows.emplace_back("entities", number(static_cast<int>(file->entities().size())));
            rows.emplace_back("outdoor", yes_no(file->is_outdoor()));
        }
        return rows;
    }

    const MapFile* file = map(instance->id);
    const MapEntity* e =
        file != nullptr ? file->try_get_entity_at(item.entity) : nullptr;
    if (file == nullptr || e == nullptr) {
        return {PropertyRow{"entity",
                            "@" + number(item.entity) + " (not in the map)"}};
    }

    const retroeng::Vec3 p = behaviour::BehaviourModel::position(*e);
    std::vector<PropertyRow> rows = {
        {"key", number(e->file_offset) + " (0x" + hex_key(e->file_offset) + ")"},
        {"kind", std::string()},  // filled below
        {"variant", std::string()},
        {"cell", number(e->cell_x) + ", " + number(e->cell_z)},
        {"DOS position", number(e->x) + ", " + number(e->y) + ", " +
                             number(e->z)},
        {"world position", rounded(p.x) + ", " + rounded(p.y) + ", " +
                               rounded(p.z)},
        {"flags", hex2(e->flags)},
        {"state", number(e->state_byte)},
        {"act", number(e->act_type)},
        {"next", number(e->link_next)},
    };
    const char* kind_name = "Prop";
    switch (kind_of(*e)) {
        case EntityKind::Prop: kind_name = "Prop"; break;
        case EntityKind::Actor: kind_name = "Actor"; break;
        case EntityKind::Light: kind_name = "Light"; break;
        case EntityKind::Robot: kind_name = "Robot"; break;
        case EntityKind::Pickup: kind_name = "Pickup"; break;
        case EntityKind::Sprite: kind_name = "Sprite"; break;
        case EntityKind::Marker: kind_name = "Marker"; break;
    }
    rows[1].second = kind_name;
    switch (e->variant()) {
        case MapEntityVariant::Mesh: rows[2].second = "Mesh"; break;
        case MapEntityVariant::Light: rows[2].second = "Light"; break;
        case MapEntityVariant::Sprite: rows[2].second = "Sprite"; break;
        default: rows[2].second = "None"; break;
    }

    switch (e->variant()) {
        case MapEntityVariant::Mesh:
            rows.emplace_back("name", file->entity_name(*e));
            rows.emplace_back("actor", yes_no(e->is_actor()));
            rows.emplace_back("angles (pitch, yaw, roll)",
                              number(e->pitch) + ", " + number(e->yaw) + ", " +
                                  number(e->roll));
            rows.emplace_back("hit points", number(e->hit_points));
            rows.emplace_back(
                "link", e->link
                            ? "@" + number(e->link->offset) + ": destroy " +
                                  number(e->link->destroy_type) + "/" +
                                  number(e->link->destroy_param) + ", next " +
                                  number(e->link->next) + ", act " +
                                  number(e->link->act_type)
                            : "-");
            rows.emplace_back("from defaults", yes_no(e->uses_defaults));
            break;
        case MapEntityVariant::Light:
            rows.emplace_back("intensity", number(e->light_intensity));
            rows.emplace_back("enable", number(e->light_enable));
            break;
        case MapEntityVariant::Sprite:
            rows.emplace_back("sprite", number(e->sprite_index) + " (bank " +
                                            number(e->sprite_bank()) +
                                            ", record " +
                                            number(e->sprite_record()) + ")");
            if (e->is_marker()) {
                rows.emplace_back("marker type", number(e->marker_type));
                rows.emplace_back("enemy type", number(e->enemy_type));
                rows.emplace_back("convoy", yes_no(e->convoy));
            } else {
                const campaign::PickupItem* pickup = nullptr;
                if (const auto items = campaign::PickupTable::items()) {
                    const auto found = items->find(e->sprite_index);
                    if (found != items->end()) {
                        pickup = &found->second;
                    }
                }
                if (pickup != nullptr) {
                    rows.emplace_back(
                        "pickup",
                        "PickupItem { Pool = " + number(pickup->pool) +
                            ", Amount = " + number(pickup->amount) +
                            ", HealPercent = " + number(pickup->heal_percent) +
                            ", Armour = " + number(pickup->armour) +
                            ", Weapon = " + number(pickup->weapon) +
                            ", MessageKey = " + pickup->message_key + " }");
                }
            }
            rows.emplace_back("param16", number(e->param16));
            rows.emplace_back("param8", number(e->param8));
            break;
        default:
            break;
    }

    for (const retroeng::WorldLink& link : world().links()) {
        if (link.from == instance->id && link.source == e->file_offset) {
            rows.emplace_back("exit", link_text(link));
        }
    }
    return rows;
}

}  // namespace skynet::editor
