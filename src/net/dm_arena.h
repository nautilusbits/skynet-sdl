#pragma once

// Port of SkyNet.Game/Net/DmArena.cs: what a deathmatch needs from a map (the
// Godot port's dm_game.gd on_level_ready): the spawns, the item spots and the
// vehicle spots. DOS MP spawn sets are markers 10, 12 ... 28, each facing the
// nearest marker of the next type, plus the single-player 0/1 pair;
// SKYNET.EXE v1.01 0x11c200 counts markers 100 / 101 / 102 as item / jeep / HK
// spots: every item (weapons too) lies on a marker 100 (0x11c34d), 101 and 102
// hold only the vehicles (0x130b00); types 30-39 come in pairs and fence the
// map, see Vehicles::MapBorder.
//
// Spawns stand at marker Y + 0x10 (as PlayerStart), lifted out of the terrain;
// item spots sit on the terrain outdoors and at the marker indoors
// (dm_game.gd _ground).

#include <array>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "net/dm_state.h"

namespace skynet::net {

using retroeng::Vec3;

class DmArena {
public:
    /// The MP spawn marker sets: 0 (the single-player pair) and 10 .. 28.
    static constexpr std::array<int, 11> spawn_sets{
        0, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28};
    static constexpr int item_marker = 100;
    static constexpr int jeep_marker = 101;
    static constexpr int hk_marker = 102;

    int map = 0;
    std::vector<DmSpawn> spawns;
    std::vector<Vec3> item_spots;

    /// Where the jeeps park, in marker order (the marker, lifted out of the
    /// terrain; the host drops it on the floor under it).
    std::vector<Vec3> jeep_spots;
    std::vector<Vec3> hk_spots;

    /// The arena of map `map_number`; nullopt when the map is missing.
    static std::optional<DmArena> load(const formats::GameData& data,
                                       int map_number);

    static DmArena from(const formats::MapFile& map,
                        const formats::WldTerrain* wld, int map_number);
};

}  // namespace skynet::net
