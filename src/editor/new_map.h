#pragma once

// Port of SkyNet.Edit/NewMap.cs: File > New Map's choices and the DOS files
// they make (MAP.NNN with MapWriter, WLD.NNN with WldFile) for a mod's maps/
// (ModMaps, MapTerrains). A map holds the player start (markers 0 and 1), the
// maptype marker and, in a mission, its end:
//
//   outdoor (flat or generated ground)          interior (another map's walls)
//      end ●   (start + 3072 north)                 end ● at its farthest spawn marker
//          |                                         start ● at its marker 0
//   start ● → facing marker 1
//
// An end is a doorway (0xF0 sprite to the next map, arrival set 0, taken by
// touch or the use key) or an objective pad (an 0xF1 sprite whose chain counts
// the briefing's one objective).

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "formats/map_writer.h"
#include "formats/wld_terrain.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::editor {

/// How a new outdoor map's ground starts.
enum class TerrainStart { Flat, Generated };

/// What a new map ends in when a mission is made of it: nothing, a doorway to
/// the next map, or the mission's end (a proximity pad that counts the one
/// objective).
enum class MapEnd { None, Doorway, Objective };

/// File > New Map's choices. `height` is a height-curve index
/// (docs/formats/wld.md), `tile` a TEXTURE.302 record, `map_type` the maptype
/// marker's value (the song, MusicTracks), `room` the interior whose walls an
/// interior copies (0: the data set's default). The sky follows the number as
/// in DOS (night with the moon outside the dusk decades 250-280).
struct NewMapSpec {
    int number = 0;
    formats::MapSetting setting = formats::MapSetting::Outdoor;
    int size = formats::WldTerrain::grid_w;
    TerrainStart terrain = TerrainStart::Flat;
    int height = 20;
    int seed = 1;
    int tile = 0;
    int map_type = 0;
    int room = 0;
};

/// A new map's files: MAP.NNN, its WLD.NNN (outdoors, absent for an
/// interior) and the key of its doorway (-1: none).
struct NewMapFiles {
    int number = 0;
    std::vector<std::uint8_t> map;
    std::optional<std::vector<std::uint8_t>> wld;
    int doorway = -1;
};

class NewMaps {
public:
    static constexpr int default_height = 20;
    /// The ground a generated field swings over, in height-curve steps either
    /// side.
    static constexpr int generated_swing = 24;
    /// How far the end stands ahead of the start outdoors, world units.
    static constexpr int end_distance = 3072;
    /// The flat ground kept round the start and the end of a generated field,
    /// world units.
    static constexpr int flat_radius = 768;
    /// The doorway sprite DOS's exits and gates use (TEXTURE.203 record 0).
    static constexpr int doorway_sprite = 203 << formats::MapWriter::sprite_bank_shift;

    /// TEXTURE.302's ground tiles (WLD layer 2 bits 0-5).
    static constexpr int tile_count = 64;

    /// The interiors a new interior copies by default: MAP.211 (SkyNET),
    /// MAP.011 (Future Shock).
    static int default_room(formats::GameKind game);

    /// The map numbers in use: the map archive's and every mod's in `mods`.
    static std::set<int> taken(const formats::GameData& data,
                               const retroeng::VirtualFileSystem* mods);

    /// The first number of the mod range not in `taken`; -1 when the range is
    /// full.
    static int first_free(const std::set<int>& taken);

    /// Why `spec` cannot be made; nullopt when it can.
    static std::optional<std::string> refuse(const NewMapSpec& spec,
                                             const formats::GameData& data,
                                             const std::set<int>& taken);

    /// The map's files. `end` says what it ends in; a doorway leads to
    /// MAP.`next`. Throws std::runtime_error when an interior's room does not
    /// load or has no start marker.
    static NewMapFiles build(const formats::GameData& data,
                             const NewMapSpec& spec,
                             MapEnd end = MapEnd::None, int next = 0);

    /// Writes `files` into the folder mod `mod_folder`; the paths written.
    static std::vector<std::string> write(const std::string& mod_folder,
                                          const NewMapFiles& files);

    /// The folder mod's maps/ and its mod.json when it has none (the mod.json
    /// in the list); the paths written.
    static std::vector<std::string> begin(const std::string& mod_folder);

    /// One file of the mod, written beside the old one and moved over it.
    /// Throws std::runtime_error when it cannot be written.
    static void write_file(const std::string& mod_folder,
                           const std::string& path,
                           const std::vector<std::uint8_t>& bytes,
                           std::vector<std::string>& written);
};

}  // namespace skynet::editor
