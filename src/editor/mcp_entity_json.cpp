#include "editor/mcp_entity_json.h"

#include <stdexcept>
#include <string>
#include <utility>

#include "retroeng/core/math.h"
#include "editor/editor_world.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

using retroeng::JsonItem;

namespace {

const char* entity_kind_lower(EntityKind kind) {
    switch (kind) {
        case EntityKind::Prop:
            return "prop";
        case EntityKind::Actor:
            return "actor";
        case EntityKind::Light:
            return "light";
        case EntityKind::Robot:
            return "robot";
        case EntityKind::Pickup:
            return "pickup";
        case EntityKind::Sprite:
            return "sprite";
        case EntityKind::Marker:
            return "marker";
    }
    return "prop";
}

}  // namespace

const formats::MapEntity& entity_or_throw(const formats::MapFile& map,
                                          int key) {
    const formats::MapEntity* const entity = map.try_get_entity_at(key);
    if (entity == nullptr) {
        throw std::runtime_error("@" + std::to_string(key) +
                                 ": the map has no entity under that key");
    }
    return *entity;
}

JsonItem entity_json(const formats::MapFile& map,
                     const formats::MapEntity& entity) {
    JsonItem item = JsonItem::new_object();
    item.add("key", entity.file_offset);
    const EntityKind kind = EditorWorld::kind_of(entity);
    item.add("kind", entity_kind_lower(kind));
    item.add("label", EditorWorld::label(map, entity));
    item.add("x", entity.x);
    item.add("y", entity.y);
    item.add("z", entity.z);
    const retroeng::Vec3 world = behaviour::BehaviourModel::position(entity);
    JsonItem position = JsonItem::new_array();
    position.add(static_cast<int>(world.x));
    position.add(static_cast<int>(world.y));
    position.add(static_cast<int>(world.z));
    item.add("world", std::move(position));
    item.add("act", entity.act_type);
    item.add("next", entity.link_next);
    if (entity.is_marker()) {
        item.add("marker", entity.marker_type);
    }
    if (kind == EntityKind::Robot) {
        item.add("robotType", entity.enemy_type);
    }
    return item;
}

}  // namespace skynet::editor
