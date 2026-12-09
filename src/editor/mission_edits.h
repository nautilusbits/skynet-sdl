#pragma once

// Port of SkyNet.Edit/MissionEdits.cs: the mission file's edits (editor plan
// step E8). Each returns a new, validated MissionFile (WorldFormatException when
// the result is not a valid one), for EditDocument::set_mission to make one undo
// step of. Everything an edit does not touch carries over as it was: the
// world's id, source hash and inputs, and the game section member by member
// (fields this build does not know included).

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/world_definition.h"
#include "assets/missions/mission_file.h"

namespace skynet::editor {

class MissionEdits {
public:
    /// The mission with some of its parts replaced, the rest as it was.
    static missions::MissionFile with(
        const missions::MissionFile& mission,
        const retroeng::WorldStart* start = nullptr,
        const std::vector<retroeng::WorldInstance>* instances = nullptr,
        const std::vector<retroeng::WorldLink>* links = nullptr,
        std::optional<missions::PlayerMode> mode = std::nullopt);

    /// The exit link from entity `source` of instance `from` set (added when
    /// there is none): to instance `to`, or back (to the instance the player
    /// came from), or closed (neither), arriving at marker set `arrival`.
    static missions::MissionFile set_exit(
        const missions::MissionFile& mission, const std::string& from,
        int source, std::optional<std::string> to, bool back, int arrival);

    /// The exit link from entity `source` of `from` removed (the game then
    /// follows the record's own target map).
    static missions::MissionFile remove_exit(
        const missions::MissionFile& mission, const std::string& from,
        int source);

    /// Play begins on `instance` at marker set `arrival` (-1: its own start).
    static missions::MissionFile set_start(
        const missions::MissionFile& mission, const std::string& instance,
        int arrival);

    /// The mission table's vehicle mode (the game section's "vehicle").
    static missions::MissionFile set_mode(
        const missions::MissionFile& mission,
        missions::PlayerMode mode);

    /// A new instance `id` of MAP.<map> (block and layer that map).
    static missions::MissionFile add_instance(
        const missions::MissionFile& mission, const std::string& id,
        int map, std::optional<std::string> group = std::nullopt);

    /// Instance `id` removed with its exit links; links into it close. Not the
    /// start instance, nor one the torpedo ride names.
    static missions::MissionFile remove_instance(
        const missions::MissionFile& mission, const std::string& id);

    /// Instance `id`'s group (null or blank: none).
    static missions::MissionFile set_group(
        const missions::MissionFile& mission, const std::string& id,
        std::optional<std::string> group);

    /// One of instance `id`'s game properties (music, vehicle); null or blank
    /// removes it.
    static missions::MissionFile set_property(
        const missions::MissionFile& mission, const std::string& id,
        const std::string& name, std::optional<std::string> value);

private:
    /// A copy of object o with member name set (in its place, or added at the
    /// end); o itself is left as it was (the undo step keeps it).
    static retroeng::JsonItem with_member(const retroeng::JsonItem& object,
                                          const std::string& name,
                                          retroeng::JsonItem value);
    static missions::MissionFile replace(
        const missions::MissionFile& mission, const std::string& id,
        const std::function<retroeng::WorldInstance(
            const retroeng::WorldInstance&)>& change);
};

}  // namespace skynet::editor
