#pragma once

// Port of SkyNet.Game/Campaign/MissionGenerator.cs: builds a MissionFile from
// the mission table and the player's MAP files: the start map, then every map
// an 0xF0 exit reaches (target 0, "back", adds none), and MAP.254 behind the
// torpedo ride when the mission holds MAP.250 and MAP.253. Each map is one
// instance (id = its number, block and layer = MAP.NNN), each exit record a
// link; an exit to a map the data lacks stays as a closed link (to null:
// refused when taken, as before).
//
// Variant maps (variants(), the Godot port's RulesSkynet.VARIANTS): the same
// place re-authored for a later phase, its own MAP file and its own WLD
// (WLD.216 = WLD.217, WLD.234 = WLD.235 = WLD.230 byte for byte). They are
// instances of one group (the base map's number); each keeps its own block,
// because a block's collision, sprites and dynamic meshes are keyed by its own
// records' file offsets.

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/world_definition.h"
#include "formats/game_data.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"

namespace skynet::missions {

class MissionGenerator {
public:
    /// Bump when what the generator writes changes for the same inputs (every
    /// mission file is then stale).
    static constexpr const char* tool_version = "1";

    /// SkyNET's variant maps -> the map whose place they re-author (Future
    /// Shock has none).
    static const std::map<int, int>& variants();

    /// The group an instance of MAP.<map> belongs to: its base map's number,
    /// or null.
    static std::optional<std::string> group_of(formats::GameKind game,
                                               int map,
                                               const std::vector<int>& maps);

    /// The source hash of a mission file: the format, game-section and tool
    /// versions, the table row and the MD5 of the inputs' names and MD5s in
    /// name order.
    static std::string source_hash_of(const Mission& mission,
                                      std::optional<int> next,
                                      const std::vector<retroeng::WorldInput>& inputs);

    /// The hash `stored`'s inputs give now (compare with a file's
    /// WorldDefinition::source_hash).
    static std::string current_source_hash(
        const formats::GameData& data, const Mission& mission,
        std::optional<int> next,
        const std::vector<retroeng::WorldInput>& stored);

    /// Builds every mission of `data`'s table.
    static std::vector<MissionFile> build_all(const formats::GameData& data);

    /// Builds `mission`'s file from `data`.
    static MissionFile build(const formats::GameData& data,
                             const Mission& mission);

    /// One place a block is used: the mission and its instance id.
    struct BlockUse {
        int mission = 0;
        std::string instance;
    };

    /// A block several missions place, with the missions and instance ids (the
    /// shared interiors).
    struct SharedBlock {
        std::string block;
        std::vector<BlockUse> uses;
    };

    static std::vector<SharedBlock> shared_blocks(
        const std::vector<MissionFile>& missions);
};

}  // namespace skynet::missions
