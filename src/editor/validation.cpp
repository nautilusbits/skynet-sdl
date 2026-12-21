#include "editor/validation.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>

// A header below may pull in windows.h, whose near/far macros break the
// physics names.
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

#include "data/game_tables.h"
#include "editor/edit_document.h"
#include "world/behaviour/behaviour_model.h"
#include "assets/missions/mission_file.h"
#include "world/collision/level_collision.h"
#include "gameplay/enemies/robots.h"
#include "retroeng/physics/intersect.h"

namespace skynet::editor {
namespace {

using mods::MapEdit;
using mods::MapEditOp;
using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;
using retroeng::Vec3;
using retroeng::WorldInstance;
using retroeng::WorldLink;
using retroeng::physics::Box;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using retroeng::physics::SphereBody;
using retroeng::physics::Triangle;

// Feet clearance and how far a probe looks: a robot more than robot_drop over
// its floor floats, a pickup more than pickup_reach over it is out of the
// player's reach.
constexpr float robot_drop = 64.0f;
constexpr float prop_drop = 32.0f;
constexpr float pickup_reach = 240.0f;
constexpr float probe_limit = 4096.0f;

std::string number(int value) { return std::to_string(value); }

std::string hex2(int value) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%02X", value);
    return text;
}

std::string map3(int value) {
    char text[16];
    std::snprintf(text, sizeof text, "%03d", value);
    return text;
}

std::string rounded(float value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.0f", static_cast<double>(value));
    return text;
}

char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// Enemy.FlyingNames.Contains: OrdinalIgnoreCase over the ASCII names.
bool is_flying_name(std::string_view name) {
    static constexpr std::string_view names[] = {"globe", "drone", "scout",
                                                 "hvrtnk", "hk_ftr", "hk_bmbr",
                                                 "flencer"};
    for (const std::string_view candidate : names) {
        if (candidate.size() != name.size()) {
            continue;
        }
        bool same = true;
        for (std::size_t i = 0; i < candidate.size(); ++i) {
            if (lower_ascii(candidate[i]) != lower_ascii(name[i])) {
                same = false;
                break;
            }
        }
        if (same) {
            return true;
        }
    }
    return false;
}

// How far down the first surface under a point is (not counting the owner's
// own); probe_limit: none.
float drop(CollisionWorld& world, Vec3 from, int self) {
    float travelled = 0.0f;
    for (int i = 0; i < 8 && travelled < probe_limit; ++i) {
        Hit hit;
        if (!world.raycast(from, -Vec3::unit_y(), probe_limit - travelled,
                           hit)) {
            break;
        }
        const float distance = from.y - hit.point.y;
        if (hit.owner != self || self < 0) {
            return travelled + distance;
        }
        travelled += distance + 1.0f;
        from = hit.point - Vec3{0.0f, 1.0f, 0.0f};
    }
    return probe_limit;
}

std::optional<ValidationRow> probe_robot(CollisionWorld& world,
                                         const std::string& instance,
                                         const MapEntity& e) {
    const Vec3 feet{
        static_cast<float>(e.x),
        -static_cast<float>(e.y + enemies::Robots::marker_lift),
        -static_cast<float>(e.z)};
    const formats::EnemyType* type = nullptr;
    if (const auto ais = data::GameTables::ais()) {
        for (const formats::EnemyType& candidate : ais->types()) {
            if (candidate.index == e.enemy_type) {
                type = &candidate;
                break;
            }
        }
    }
    if (world.overlaps(SphereBody(24.0f, {Vec3{0.0f, 48.0f, 0.0f}}), feet)) {
        return ValidationRow{ValidationLevel::Warning, Validator::inside,
                             instance, e.file_offset, "robot inside geometry"};
    }

    if (type != nullptr && (is_flying_name(type->name) || type->state == 11)) {
        return std::nullopt;  // flyers and path vehicles keep their height
    }

    const float fall =
        drop(world, feet + Vec3{0.0f, 8.0f, 0.0f}, -1) - 8.0f;
    if (fall <= robot_drop) {
        return std::nullopt;
    }
    return ValidationRow{
        ValidationLevel::Warning, Validator::floating, instance,
        e.file_offset,
        fall >= probe_limit ? "robot with no floor under it"
                            : "robot floats " + rounded(fall) +
                                  " over the floor"};
}

std::optional<ValidationRow> probe_pickup(CollisionWorld& world,
                                          const std::string& instance,
                                          const MapEntity& e) {
    const Vec3 at = behaviour::BehaviourModel::position(e);
    if (world.overlaps(SphereBody(8.0f), at)) {
        return ValidationRow{ValidationLevel::Warning, Validator::inside,
                             instance, e.file_offset, "pickup inside geometry"};
    }

    const float fall = drop(world, at, -1);
    if (fall <= pickup_reach) {
        return std::nullopt;
    }
    return ValidationRow{
        ValidationLevel::Warning, Validator::reach, instance, e.file_offset,
        fall >= probe_limit
            ? "pickup with no floor under it"
            : "pickup " + rounded(fall) + " over the floor, out of reach"};
}

std::optional<ValidationRow> probe_prop(CollisionWorld& world,
                                        const std::string& instance,
                                        const MapEntity& e) {
    // The prop's own triangles give its box; one without collision is not
    // probed.
    const Vec3 at = behaviour::BehaviourModel::position(e);
    std::vector<Triangle> near;
    world.gather(Box{at - Vec3{4096.0f, 4096.0f, 4096.0f},
                     at + Vec3{4096.0f, 4096.0f, 4096.0f}},
                 near);
    Box box = Box::empty();
    for (const Triangle& triangle : near) {
        if (triangle.owner != e.file_offset) {
            continue;
        }
        const Box bounds{triangle.min(), triangle.max()};
        box = box.is_empty() ? bounds : box.union_with(bounds);
    }

    if (box.is_empty()) {
        return std::nullopt;
    }

    const Vec3 size = box.max - box.min;
    const Vec3 centre = (box.min + box.max) * 0.5f;
    const float radius =
        std::max(4.0f, 0.25f * std::min(size.x, std::min(size.y, size.z)));
    for (const Triangle& triangle : near) {
        if (triangle.owner == e.file_offset) {
            continue;
        }
        const Vec3 closest = retroeng::physics::intersect::closest_point(
            centre, triangle.a, triangle.b, triangle.c);
        if (retroeng::distance_squared(closest, centre) < radius * radius) {
            return ValidationRow{ValidationLevel::Warning, Validator::inside,
                                 instance, e.file_offset,
                                 "prop inside other geometry"};
        }
    }

    const float fall = drop(
        world, Vec3{centre.x, box.min.y - 1.0f, centre.z}, e.file_offset);
    if (fall <= prop_drop) {
        return std::nullopt;
    }
    return ValidationRow{
        ValidationLevel::Warning, Validator::floating, instance,
        e.file_offset,
        fall >= probe_limit ? "prop with no floor under it"
                            : "prop floats " + rounded(fall) +
                                  " over the floor"};
}

}  // namespace

struct Validator::CachedWorld {
    const MapFile* map = nullptr;
    LevelCollisionWorld collision;
};

Validator::Validator(formats::GameData& data) : data_(data) {}

Validator::~Validator() = default;

std::vector<ValidationRow> Validator::run(EditDocument& doc) {
    std::vector<ValidationRow> rows;
    const std::shared_ptr<const missions::MissionFile>& mission = doc.mission();
    const std::set<std::string> layers(doc.layers().begin(),
                                       doc.layers().end());
    const MapLookup map_of = [&doc, &layers](const std::string& id)
        -> const MapFile* {
        if (!doc.mission()) {
            return nullptr;
        }
        const WorldInstance* instance = doc.mission()->world().instance(id);
        if (instance == nullptr || layers.count(instance->layer) == 0) {
            return nullptr;
        }
        return &doc.map(instance->layer);
    };

    for (const std::string& layer : doc.layers()) {
        std::string instance = layer;
        if (mission) {
            for (const WorldInstance& i : mission->world().instances()) {
                if (i.layer == layer) {
                    instance = i.id;
                    break;
                }
            }
        }
        const MapFile& map = doc.map(layer);
        const MapFile& base_map = doc.base_map(layer);
        const std::vector<ValidationRow> before =
            layer_issues(mission.get(), instance, base_map, map_of);
        std::set<std::pair<std::string, int>> known;
        for (const ValidationRow& row : before) {
            known.insert({row.code, row.entity});
        }
        for (ValidationRow row_value :
             layer_issues(mission.get(), instance, map, map_of)) {
            if (row_value.level == ValidationLevel::Error &&
                known.count({row_value.code, row_value.entity}) != 0) {
                row_value.level = ValidationLevel::Warning;
                row_value.text += " (as in the DOS map)";
            }
            rows.push_back(std::move(row_value));
        }

        for (ValidationRow& row_value : probe(doc, layer, instance, map)) {
            rows.push_back(std::move(row_value));
        }

        for (const ChainChange& change : graph_diff(layer, base_map, map)) {
            rows.push_back(ValidationRow{
                ValidationLevel::Info, "graph", instance, change.head,
                "trigger chain @" + number(change.head) + " " + change.what +
                    " (" + number(static_cast<int>(change.keys.size())) +
                    " record" + (change.keys.size() == 1 ? "" : "s") + ")"});
        }
    }

    if (mission) {
        for (ValidationRow& row_value :
             mission_issues(*mission, layers, map_of)) {
            rows.push_back(std::move(row_value));
        }
    }

    std::stable_sort(rows.begin(), rows.end(),
                     [](const ValidationRow& a, const ValidationRow& b) {
                         if (a.level != b.level) {
                             return a.level < b.level;
                         }
                         if (a.instance != b.instance) {
                             return a.instance < b.instance;
                         }
                         return a.entity < b.entity;
                     });
    return rows;
}

// ---- the layer's records ----------------------------------------------------
std::vector<ValidationRow> Validator::layer_issues(
    const missions::MissionFile* mission, const std::string& instance,
    const MapFile& map, const MapLookup& map_of) {
    std::vector<ValidationRow> rows;
    const std::vector<int>& known_acts = TriggerChains::known_acts();
    int starts = 0;
    for (const MapEntity& e : map.entities()) {
        if (e.link_next > 0 && e.link_next != e.file_offset &&
            map.try_get_entity_at(e.link_next) == nullptr) {
            rows.push_back(row(
                ValidationLevel::Error, dangling_next, instance, e,
                "next @" + number(e.link_next) +
                    " is no entity of the map"));
        }

        if (e.marker_type < 0 && e.act_type > 0 &&
            !std::binary_search(known_acts.begin(), known_acts.end(),
                                e.act_type)) {
            rows.push_back(row(ValidationLevel::Error, unknown_act, instance,
                               e, "act " + hex2(e.act_type) +
                                      " is not in the act table"));
        }

        if (e.variant() == MapEntityVariant::Sprite && e.marker_type == 0 &&
            ++starts > 1) {
            rows.push_back(row(ValidationLevel::Error, duplicate_start,
                               instance, e,
                               "a second player start (the game uses the "
                               "first)"));
        }

        if (mission != nullptr && e.marker_type < 0 &&
            e.act_type == behaviour::ActRules::exit_act &&
            mission->world().link(instance, e.file_offset) == nullptr) {
            // No mission link: the game goes by the record's own map and
            // marker set.
            const WorldInstance* to = mission->instance_of(e.param16);
            if (to == nullptr) {
                rows.push_back(row(ValidationLevel::Error, exit_target,
                                   instance, e,
                                   "exit to MAP." + map3(e.param16) +
                                       ", which the mission lacks (no exit "
                                       "link)"));
            } else if (e.param8 > 0) {
                if (const MapFile* target = map_of(to->id);
                    target != nullptr && !has_set(*target, e.param8)) {
                    rows.push_back(row(
                        ValidationLevel::Warning, arrival, instance, e,
                        "exit to " + to->id + ": arrival set " +
                            number(e.param8) +
                            " is not in its map; the game uses its start"));
                }
            }
        }
    }

    for (const DeadLoop& dead : dead_loops(map)) {
        rows.push_back(ValidationRow{
            ValidationLevel::Warning, loop, instance, dead.head,
            "a chain loop of " + number(dead.count) +
                " records that nothing leads into or starts"});
    }
    return rows;
}

std::vector<ValidationRow> Validator::mission_issues(
    const missions::MissionFile& mission,
    const std::set<std::string>& layers, const MapLookup& map_of) {
    std::vector<ValidationRow> rows;
    for (const WorldInstance& i : mission.world().instances()) {
        if (layers.count(i.layer) == 0) {
            rows.push_back(ValidationRow{
                ValidationLevel::Error, no_layer, i.id, -1,
                "layer " + i.layer + " did not load"});
        }
    }

    const retroeng::WorldStart& start_at = mission.world().start();
    if (const MapFile* start_map = map_of(start_at.instance)) {
        const bool missing =
            start_at.arrival > 0
                ? !has_set(*start_map, start_at.arrival)
                : std::none_of(
                      start_map->entities().begin(),
                      start_map->entities().end(),
                      [](const MapEntity& e) {
                          return e.variant() == MapEntityVariant::Sprite &&
                                 e.marker_type == 0;
                      });
        if (missing) {
            rows.push_back(ValidationRow{
                ValidationLevel::Error, Validator::start, start_at.instance, -1,
                start_at.arrival > 0
                    ? "the mission starts at arrival set " +
                          number(start_at.arrival) + ", which its map lacks"
                    : std::string("the mission's start instance has no player "
                                  "start marker")});
        }
    }

    for (const WorldLink& link : mission.world().links()) {
        const MapFile* from = map_of(link.from);
        if (from == nullptr) {
            continue;
        }

        const MapEntity* source = from->try_get_entity_at(link.source);
        if (source == nullptr) {
            rows.push_back(ValidationRow{
                ValidationLevel::Error, link_source, link.from, -1,
                "exit link from @" + number(link.source) +
                    ", which is no entity of the map"});
            continue;
        }

        if (source->marker_type >= 0 ||
            source->act_type != behaviour::ActRules::exit_act) {
            rows.push_back(row(
                ValidationLevel::Warning, link_source, link.from, *source,
                "exit link from a record whose act is " +
                    hex2(source->act_type) + ", not an exit"));
        }

        if (link.to && link.arrival > 0) {
            if (const MapFile* target = map_of(*link.to);
                target != nullptr && !has_set(*target, link.arrival)) {
                rows.push_back(row(
                    ValidationLevel::Warning, arrival, link.from, *source,
                    "exit to " + *link.to + ": arrival set " +
                        number(link.arrival) +
                        " is not in its map; the game uses its start"));
            }
        }
    }
    return rows;
}

bool Validator::has_set(const MapFile& map, int set) {
    return std::any_of(
        map.entities().begin(), map.entities().end(),
        [set](const MapEntity& e) {
            return e.variant() == MapEntityVariant::Sprite && e.is_marker() &&
                   e.marker_type == set;
        });
}

// ---- the trigger graph ------------------------------------------------------
std::vector<DeadLoop> Validator::dead_loops(const MapFile& map) {
    return skynet::editor::dead_loops(map);
}

std::vector<ChainChange> Validator::graph_diff(const std::string& layer,
                                               const MapFile& base,
                                               const MapFile& edited) {
    return skynet::editor::graph_diff(layer, base, edited);
}

// ---- the collision probe ----------------------------------------------------
std::vector<ValidationRow> Validator::probe(EditDocument& doc,
                                            const std::string& layer,
                                            const std::string& instance,
                                            const MapFile& map) {
    std::vector<int> keys;
    std::set<int> seen;
    for (const MapEdit& edit : doc.layer(layer).edits()) {
        if (edit.op != MapEditOp::Delete && seen.insert(edit.key).second) {
            keys.push_back(edit.key);
        }
    }

    std::vector<int> probed;
    for (const int key : keys) {
        const MapEntity* e = map.try_get_entity_at(key);
        if (e == nullptr) {
            continue;
        }
        const EntityKind kind = EditorWorld::kind_of(*e);
        if (kind == EntityKind::Robot || kind == EntityKind::Prop ||
            kind == EntityKind::Actor || kind == EntityKind::Pickup) {
            probed.push_back(key);
        }
    }
    if (probed.empty()) {
        return {};
    }

    CollisionWorld& collision = world(layer, doc.map_number(layer), map);
    std::vector<ValidationRow> rows;
    for (const int key : probed) {
        const MapEntity* e = map.try_get_entity_at(key);
        if (e == nullptr) {
            continue;
        }
        std::optional<ValidationRow> found;
        switch (EditorWorld::kind_of(*e)) {
            case EntityKind::Robot:
                found = probe_robot(collision, instance, *e);
                break;
            case EntityKind::Pickup:
                found = probe_pickup(collision, instance, *e);
                break;
            default:
                found = probe_prop(collision, instance, *e);
                break;
        }
        if (found) {
            rows.push_back(std::move(*found));
        }
    }
    return rows;
}

CollisionWorld& Validator::world(const std::string& layer, int map_number,
                                 const MapFile& map) {
    const auto found = collision_.find(layer);
    if (found != collision_.end() && found->second->map == &map) {
        return *found->second->collision.world;
    }

    std::optional<formats::WldTerrain> wld;
    if (map.is_outdoor()) {
        wld = data_.load_wld(map_number);
        if (!wld) {
            if (auto fitted = data_.load_wld_for(map_number)) {
                wld = std::move(fitted->first);
            }
        }
    }
    LevelCollisionWorld built = LevelCollision::build(
        data_, map, wld ? &*wld : nullptr);
    auto entry = std::make_unique<CachedWorld>();
    entry->map = &map;
    entry->collision = std::move(built);
    collision_[layer] = std::move(entry);
    return *collision_[layer]->collision.world;
}

ValidationRow Validator::row(ValidationLevel level, const char* code,
                             const std::string& instance, const MapEntity& e,
                             std::string text) {
    return ValidationRow{level, code, instance, e.file_offset,
                         std::move(text)};
}

}  // namespace skynet::editor
