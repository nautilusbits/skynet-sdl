#pragma once

// Port of SkyNet.Formats/MapWriter.cs: writes a MAP.NNN in the DOS layout
// MapFile::parse reads (docs/formats/map.md).

#include <cstdint>
#include <string>
#include <vector>

#include "formats/map_file.h"

namespace skynet::formats {

/// Whether a map stands outdoors on a WLD under the sky or is an interior
/// (MAP+0x2344).
enum class MapSetting { Outdoor, Interior };

/// One record a new map holds, in DOS units (Y down) and 11-bit angles. Which
/// fields count follows the variant: a mesh its name, angles, hit points and
/// link record (written when it has an act or a next); a light its intensity
/// and enable; a sprite or marker (bank 299) its sprite and params.
/// `next` is the index of another record of the same write() call (-1: none);
/// the writer turns it into that record's file offset.
struct MapRecord {
    MapEntityVariant variant = MapEntityVariant::None;
    int x = 0;
    int y = 0;
    int z = 0;
    int pitch = 0;
    int yaw = 0;
    int roll = 0;
    int name_index = 0;
    int hit_points = 0;
    bool actor = false;
    int intensity = 0;
    int light_enable = 0;
    int sprite = 0;
    int param16 = 0;
    int param8 = 0;
    int state = 0;
    int act = 0;
    int next = -1;

    /// A placement marker of type `type` (sprite bank 299).
    static MapRecord marker(int type, int x, int y, int z);
};

/// The written file and each input record's file offset (its key), in the
/// order the records were given.
struct MapWriteResult {
    std::vector<std::uint8_t> bytes;
    std::vector<int> offsets;
};

/// Writes a MAP.NNN in the DOS layout MapFile::parse reads: the header (grid
/// size, the 0x253C and 0xFFFFFFFF signature words, the name slots, an empty
/// per-name defaults list, the outdoor flag), the cell grid of chain heads,
/// the entity blocks cell by cell (head + sub-record at entity + 25) and the
/// variant-1 link records after them.
///
///   0x0000 header   0x253C u32[W*H] chain heads   blocks (48 / 35 / 36 bytes)
///   link records (10 bytes)
///
/// Header words the format does not explain are written 0. write() throws
/// std::invalid_argument for a record outside the grid, a name too long or too
/// many names.
class MapWriter {
public:
    static constexpr int sprite_bank_shift = 7;
    /// The cell side, world units (cell = coordinate >> 10).
    static constexpr int cell_shift = 10;
    /// The name slots between 0x14 and the defaults head at 0x233C.
    static constexpr int max_names =
        (MapFile::defaults_head_offset - MapFile::names_offset) /
        MapFile::name_length;

    /// The file for `records` on a `grid_width` x `grid_height` cell grid;
    /// the result's offsets are each record's file offset (its key).
    static MapWriteResult write(int grid_width, int grid_height,
                                MapSetting setting,
                                const std::vector<std::string>& names,
                                const std::vector<MapRecord>& records);
};

}  // namespace skynet::formats
