#pragma once

// Port of SkyNet.Edit/Validation.cs: the editor's validation (docs/plans/
// editor-vr-menus.md, 1.4 and step E10): the edited layers' records (next links
// to no entity, chain loops nothing starts, acts the act table lacks, exits to
// maps the mission lacks or to arrival sets their target lacks, duplicate
// player starts), the mission's start and exit links, a collision probe of the
// robots, props and pickups the layers moved or added (inside geometry,
// floating, out of reach), and the static trigger graph of each layer against
// its base map (the verifier's node set and modes).
//
// A layer record whose problem the DOS map already has is a warning, not an
// error: an unmodified mission has no errors of its own.

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "editor/editor_world.h"
#include "editor/trigger_graph.h"
#include "formats/map_file.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::missions {
class MissionFile;
}  // namespace skynet::missions

namespace skynet::editor {

class EditDocument;

/// One problem of the edited mission: its level, its code (one of
/// Validator's constants), the instance and entity it is about (entity -1: the
/// instance itself) and the text the panel shows.
struct ValidationRow {
    ValidationLevel level = ValidationLevel::Info;
    std::string code;
    std::string instance;
    int entity = -1;
    std::string text;

    /// The outliner row the problem points at.
    OutlinerItem item() const { return OutlinerItem{instance, entity}; }
};

/// The editor's validation: every layer of the document checked against its
/// base map and probed for collision, the mission's start and exits, and the
/// trigger graph diff of each layer.
class Validator {
public:
    // The codes of the rows, as the panel shows them.
    static constexpr const char* dangling_next = "next";
    static constexpr const char* loop = "loop";
    static constexpr const char* unknown_act = "act";
    static constexpr const char* exit_target = "exit";
    static constexpr const char* arrival = "arrival";
    static constexpr const char* duplicate_start = "start-dup";
    static constexpr const char* start = "start";
    static constexpr const char* link_source = "link";
    static constexpr const char* inside = "inside";
    static constexpr const char* floating = "floating";
    static constexpr const char* reach = "reach";
    static constexpr const char* no_layer = "layer";

    /// Validates the maps of `data`'s game.
    explicit Validator(formats::GameData& data);
    ~Validator();

    Validator(const Validator&) = delete;
    Validator& operator=(const Validator&) = delete;

    /// Every row of the document: errors first, then warnings, then info, each
    /// in instance and key order.
    std::vector<ValidationRow> run(EditDocument& doc);

    /// True when the map has marker set `set` (PlayerStart.Find's arrival
    /// marker).
    static bool has_set(const formats::MapFile& map, int set);

    /// The next-link cycles of the map that no record outside leads into and no
    /// record in starts: each by its lowest key and its length.
    static std::vector<DeadLoop> dead_loops(const formats::MapFile& map);

    /// The verifier's static trigger graph of `edited` against `base`: the
    /// chains whose records are all new (added), all gone (removed), or that
    /// have a record added, removed or changed (changed).
    static std::vector<ChainChange> graph_diff(const std::string& layer,
                                               const formats::MapFile& base,
                                               const formats::MapFile& edited);

private:
    using MapLookup = std::function<const formats::MapFile*(const std::string&)>;

    struct CachedWorld;

    // Feet clearance and how far a probe looks: a robot more than robot_drop
    // over its floor floats, a pickup more than pickup_reach over it is out of
    // the player's reach (DOS jump 177 plus the body).
    static constexpr float robot_drop = 64.0f;
    static constexpr float prop_drop = 32.0f;
    static constexpr float pickup_reach = 240.0f;
    static constexpr float probe_depth = 4096.0f;

    static std::vector<ValidationRow> layer_issues(
        const missions::MissionFile* mission, const std::string& instance,
        const formats::MapFile& map, const MapLookup& map_of);
    static std::vector<ValidationRow> mission_issues(
        const missions::MissionFile& mission,
        const std::set<std::string>& layers, const MapLookup& map_of);
    std::vector<ValidationRow> probe(EditDocument& doc,
                                     const std::string& layer,
                                     const std::string& instance,
                                     const formats::MapFile& map);
    retroeng::physics::CollisionWorld& world(const std::string& layer,
                                             int number,
                                             const formats::MapFile& map);
    static ValidationRow row(ValidationLevel level, const char* code,
                             const std::string& instance,
                             const formats::MapEntity& entity,
                             std::string text);

    formats::GameData& data_;
    std::map<std::string, std::unique_ptr<CachedWorld>> collision_;
};

}  // namespace skynet::editor
