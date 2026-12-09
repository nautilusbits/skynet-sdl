#pragma once

// Port of SkyNet.Game/Baking/MapBaker.cs (the original look's core): builds a
// MapBlock from the player's game data with no GPU: the ground, the static
// batch (per texture, split per 1024-unit map cell), the robots' rest pose, the
// dynamic meshes per stage, the sprite placements and the collision triangles,
// exactly as Level and LevelCollision build them from the raw files.
//
// Every read goes through BakeInputs, which hashes it: the block records its
// inputs and their source hash, so BlockStore can tell a stale block with
// current_source_hash(). The ground is a shared MapGround layer (one per WLD);
// the block keeps its crop and the layer's path.
//
// The enhanced look's lamps are EmissiveLamps::for_map: the art lamps the
// EmissionClassifier finds in the models' textures, then the map's fires.

#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/virtual_file_system.h"
#include "formats/game_data.h"
#include "world/baking/bake_inputs.h"
#include "world/baking/map_block.h"

namespace skynet::baking {

class MapBaker {
public:
    /// The baker's own version: bump it when what a bake produces changes.
    static constexpr const char* tool_version = "14";

    /// The side of the map cells the static batch is split by, world units.
    static constexpr float cell_size = formats::MapFile::cell_size;

    /// A robot's marker Y is its eye: DOS places it at Y + 0x10.
    static constexpr int enemy_lift = 0x10;
    static constexpr int max_segment_depth = 4;

    /// Border boxes grow by this much for the ground built (the Godot port's
    /// TERRAIN_VIEW_MARGIN).
    static constexpr float terrain_view_margin = 16000.0f * 1.8f + 200.0f * 2.0f;
    static constexpr float terrain_entity_pad = 1024.0f;

    /// The block's path inside the system mod or a mod.
    static std::string path_of(int number);

    /// Every map number in the data's map archive, ascending.
    static std::vector<int> map_numbers(const formats::GameData& data);

    /// The source hash of a set of inputs: the format and tool versions and the
    /// MD5 of the inputs' names and MD5s in name order.
    static std::string source_hash_of(const std::vector<BlockInput>& inputs);

    /// The source hash the data gives now for a block's inputs (each input
    /// read and hashed again).
    static std::string current_source_hash(
        BakeInputs& inputs, const std::vector<BlockInput>& stored);

    /// Bakes `number` from `data`; nullopt when the map is missing or does not
    /// parse (and no `edited` map is given).
    /// `edited`: the map to bake in place of the file and its layer (an
    /// editor's, in memory). `tables`: where the tables and layers come from;
    /// null: the tables in effect (BakeTables::current()).
    static std::optional<MapBlock> bake(
        const formats::GameData& data, int number,
        const formats::MapFile* edited = nullptr,
        const BakeTables* tables = nullptr);

    /// The heightmap cells an outdoor map builds its ground over (the Godot
    /// port's terrain_crop): its border boxes (marker pairs 30-39) grown by the
    /// view margin, and every entity with a pad round it; the whole field
    /// (all zeros) when there is no border box.
    static TerrainCells terrain_crop(const formats::MapFile& map);
};

}  // namespace skynet::baking
