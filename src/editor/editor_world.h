#pragma once

// Port of SkyNet.Edit/EditorWorld.cs: the mission being edited, read-only as
// far as this class goes. Its world file (instances, links, start) and each
// instance's map, parsed on first use, with the entities grouped by kind and
// the properties panel's rows.

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/world_definition.h"
#include "formats/map_file.h"
#include "assets/missions/mission_file.h"

namespace skynet::editor {


/// What the outliner groups a map's entities by.
enum class EntityKind { Prop, Actor, Light, Robot, Pickup, Sprite, Marker };

/// A kind's name ("Prop", "Actor", ...), as the outliner and the panels show
/// it.
std::string kind_name(EntityKind kind);

/// An outliner row: an instance of the mission (entity -1) or one entity of an
/// instance's map, keyed by its MAP file offset (the key behaviour, saves and
/// links use).
struct OutlinerItem {
    std::string instance;
    int entity = -1;

    bool is_instance() const { return entity < 0; }

    bool operator==(const OutlinerItem& other) const {
        return entity == other.entity && instance == other.instance;
    }
    bool operator!=(const OutlinerItem& other) const { return !(*this == other); }
    bool operator<(const OutlinerItem& other) const {
        if (instance != other.instance) {
            return instance < other.instance;
        }
        return entity < other.entity;
    }
};

/// A field row of the properties panel.
using PropertyRow = std::pair<std::string, std::string>;

/// The mission being edited, read-only for now: its world file (instances,
/// links, start) and each instance's map, parsed on first use, with the
/// entities grouped by kind and the properties panel's rows.
class EditorWorld {
public:
    /// An instance's map, null when it does not load.
    using MapLoader =
        std::function<std::optional<formats::MapFile>(const retroeng::WorldInstance&)>;

    /// The mission with each instance's map from `load_map` (an edited
    /// document's).
    EditorWorld(std::shared_ptr<const missions::MissionFile> mission,
                MapLoader load_map);

    const missions::MissionFile& mission() const { return *mission_; }
    const retroeng::WorldDefinition& world() const { return mission_->world(); }

    /// Every outliner kind, in the order the outliner shows them.
    static const std::array<EntityKind, 7>& kinds();

    /// The map an instance shows (its layer's base map).
    static int map_of(const retroeng::WorldInstance& instance) {
        return missions::MissionFile::layer_map(instance);
    }

    /// The instance's map, parsed once (null: it does not load).
    const formats::MapFile* map(const std::string& instance);

    /// Forgets the parsed maps of the instances playing `layer` (nullopt: all):
    /// its edits changed.
    void invalidate(const std::optional<std::string>& layer = std::nullopt);

    /// The instance's entities of one kind, in file order.
    const std::vector<formats::MapEntity>& entities(const std::string& instance,
                                                    EntityKind kind);

    /// Which outliner group an entity goes in.
    static EntityKind kind_of(const formats::MapEntity& entity);

    /// An entity's row in the outliner: its kind's name for it and its key.
    static std::string label(const formats::MapFile& map,
                             const formats::MapEntity& entity);

    /// The properties panel's rows for an outliner item (read-only).
    std::vector<PropertyRow> properties(const OutlinerItem& item);

private:
    struct Entry {
        std::optional<formats::MapFile> map;
        std::map<EntityKind, std::vector<formats::MapEntity>> kinds;
    };

    Entry& entry(const std::string& instance);

    std::shared_ptr<const missions::MissionFile> mission_;
    MapLoader load_map_;
    std::map<std::string, Entry> maps_;
};

}  // namespace skynet::editor
