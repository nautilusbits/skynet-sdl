#pragma once

// Port of SkyNet.Formats/MapFile.cs: MAP.NNN, one level's entities, their cell
// chains, per-name defaults and link action records.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// An entity's variant, flags bits 0-1.
enum class MapEntityVariant : std::uint8_t {
    /// Variant 0: no sub-record is read (not seen in shipped maps).
    None = 0,
    /// Variant 1: a placed .3D mesh or actor (23-byte sub-record).
    Mesh = 1,
    /// Variant 2: a point light (10-byte sub-record).
    Light = 2,
    /// Variant 3: a billboard sprite or a placement marker (11-byte sub-record).
    Sprite = 3,
};

/// The 10-byte link record a variant-1 entity points at: destruction data and
/// the action chain.
struct MapLinkRecord {
    static constexpr int size = 10;

    /// File offset of the record.
    int offset = 0;
    /// +0: index into the destruction table.
    int destroy_type = 0;
    /// +1 (i16): blast parameter for destruction type 0.
    int destroy_param = 0;
    /// +3 (u16): meaning unknown.
    int unknown3 = 0;
    /// +5 (i32): next entity in the action chain, <= 0 ends.
    int next = 0;
    /// +9: action type.
    int act_type = 0;
};

/// One node of the per-name defaults list at 0x233C: a variant-1 entity of that
/// name with no link record of its own (and not an actor) takes these values,
/// and `link`, the record at `link_offset` when it lies inside the file.
struct MapDefault {
    int node_offset = 0;
    int name_index = 0;
    int link_offset = 0;
    int hit_points = 0;
    int state_byte = 0;
    std::optional<MapLinkRecord> link;
};

/// One entity block of a MAP file. Fields that do not apply to the variant keep
/// the "unset" values (-1 for indices, 0 otherwise). `block` and `sub_record`
/// keep the raw bytes so fields not decoded here stay readable.
struct MapEntity {
    /// File offset of the block: the key action chains point at.
    int file_offset = 0;
    /// The grid cell whose chain holds the entity.
    int cell_x = 0;
    int cell_z = 0;
    /// World position, DOS axes (Y down: negative is up), used verbatim.
    int x = 0;
    int y = 0;
    int z = 0;
    /// The flags byte (+20): bits 0-1 variant, 0x08 skip, 0x40 actor.
    std::uint8_t flags = 0;
    /// +0: next block in the cell's chain (0, 0xFFFFFFFE or 0xFFFFFFFF end it).
    std::uint32_t next_in_cell = 0;
    /// +4: unused / back pointer.
    std::uint32_t word4 = 0;
    /// File offset the sub-record was read from.
    int sub_record_offset = 0;
    /// The whole block (`MapFile::block_length(flags)` bytes).
    std::vector<std::uint8_t> block;
    /// The sub-record (23 / 10 / 11 bytes for variants 1 / 2 / 3), clipped to
    /// the file.
    std::vector<std::uint8_t> sub_record;

    MapEntityVariant variant() const {
        return static_cast<MapEntityVariant>(flags & 3);
    }
    /// Flags 0x40 on a variant-1 entity: an actor (mesh from MDMDENMS.BSA).
    bool is_actor() const { return (flags & 0x40) != 0; }

    // ---- variant 1 ----
    /// sub+0: pitch (about X), raw i32.
    int pitch = 0;
    /// sub+4: yaw (about Y), raw i32.
    int yaw = 0;
    /// sub+8: roll (about Z), raw i32.
    int roll = 0;
    /// sub+0x0C: index into MapFile::names(); -1 for other variants.
    int name_index = -1;
    /// sub+0x0E, or the per-name default.
    int hit_points = 0;
    /// sub+0x10 (u16): meaning unknown.
    int sub10 = 0;
    /// sub+0x13 as stored: the entity's own link record offset (< 1 = none).
    int own_link_offset = 0;
    /// The link record offset in effect (own, or the per-name default's).
    int link_offset = 0;
    /// The link record in effect, when it lies inside the file.
    std::optional<MapLinkRecord> link;
    /// hp, state byte and link came from the defaults; an editor must not write
    /// them back into the entity.
    bool uses_defaults = false;

    // ---- variant 2 ----
    /// sub+0 (u16): light intensity; -1 for other variants.
    int light_intensity = -1;
    /// sub+8 (read as u16): the light is added only when > 0.
    int light_enable = 0;

    // ---- variant 3 ----
    /// sub+0 (u16): sprite index, bank = >> 7, record = & 0x7F; -1 otherwise.
    int sprite_index = -1;
    /// sub+2 (u16): per-use value.
    int param16 = 0;
    /// sub+4 (u8): per-use value.
    int param8 = 0;
    /// Marker type (sprite_index & 0x7F) for markers, else -1.
    int marker_type = -1;
    /// Markers: sub+10 & 0x7F (the enemy type of an enemy-start marker), else -1.
    int enemy_type = -1;
    /// Markers: bit 7 of sub+10, a convoy vehicle.
    bool convoy = false;

    // ---- action chain, every variant ----
    /// The state byte (v1 sub+0x12 or default, v2 sub+2, v3 sub+5).
    int state_byte = 0;
    /// Next entity of the action chain (<= 0 ends): v1 link+5, v2 sub+4, v3 sub+6.
    int link_next = 0;
    /// Action type: v1 link+9, v2 sub+3, v3 sub+10.
    int act_type = 0;

    int sprite_bank() const {
        return sprite_index < 0 ? -1 : sprite_index >> 7;
    }
    int sprite_record() const {
        return sprite_index < 0 ? -1 : sprite_index & 0x7F;
    }
    /// Variant 3 with bank 299: a placement marker, not a sprite.
    bool is_marker() const;

    double pitch_radians() const;
    double yaw_radians() const;
    double roll_radians() const;
};

/// MAP.NNN, one level's entities. Header: u32 word 0 (unknown), grid width at
/// +4, height at +8, 0x253C at +12 and 0xFFFFFFFF at +16 (both checked as a
/// signature), 8-byte name slots from 0x14, the per-name defaults list head at
/// 0x233C, the outdoor flag at 0x2344, and the cell grid of u32 chain heads at
/// 0x253C. The name table has no count: exactly max(name index) + 1 slots are
/// read after the entity walk.
class MapFile {
public:
    /// The side of a map's cells, world units.
    static constexpr float cell_size = 1024.0f;
    static constexpr int grid_offset = 0x253C;
    static constexpr int names_offset = 0x14;
    static constexpr int name_length = 8;
    static constexpr std::uint32_t header_sentinel = 0xFFFFFFFF;
    static constexpr int defaults_head_offset = 0x233C;
    /// MAP+9028: 1 = outdoor (load WLD, draw sky), else interior.
    static constexpr int outdoor_flag_offset = 0x2344;
    /// Shortest entity block (variant 2: 25 + 10 bytes).
    static constexpr int block_min = 35;
    static constexpr int head_length = 25;
    static constexpr int max_grid_side = 1024;
    static constexpr int max_chain_length = 1024;
    /// The sprite bank that marks a variant-3 entity as a placement marker.
    static constexpr int marker_bank = 299;
    /// The first key an added entity takes: 2^24, past any DOS map's offsets.
    static constexpr int first_added_key = 1 << 24;

    /// Parses a MAP file; nullopt when it is shorter than 0x253C, the
    /// signature words are wrong, a grid side is 0 or over 1024, or the grid
    /// runs past the end of the file.
    static std::optional<MapFile> parse(ByteSpan bytes);

    /// 11-bit angle (& 0x7FF, 2048 = 360 degrees) in radians.
    static double angle_radians(int angle);

    /// On-disk block length for a flags byte: 48 / 35 / 36 for variants 1 / 2 /
    /// 3 (and 0).
    static int block_length(int flags);

    /// Sub-record length per variant: 23 / 10 / 11 (variant 0 reads none).
    static int sub_record_length(int flags);

    /// The u32 chain head of cell (cx, cz); 0 outside the grid.
    std::uint32_t cell_head(int cx, int cz) const;

    /// The (non-skipped) entity whose block starts at `file_offset`, for chain
    /// walks; null when there is none.
    const MapEntity* try_get_entity_at(int file_offset) const;

    /// A variant-1 entity's name, "" when it has none.
    std::string entity_name(const MapEntity& entity) const;

    /// This map with `entities` in place of its own (in walk order; a key at or
    /// above first_added_key is an added one) and `names` as the name table:
    /// what a map layer builds.
    MapFile with(const std::vector<MapEntity>& entities,
                 const std::optional<std::vector<std::string>>& names =
                     std::nullopt) const;

    /// Header bytes 0 .. 0x253C, raw (name slots, defaults head, outdoor flag,
    /// unknown words).
    const std::vector<std::uint8_t>& header() const { return header_; }
    /// Header word 0 (cell count? unused).
    std::uint32_t word0() const { return word0_; }
    int grid_width() const { return grid_width_; }
    int grid_height() const { return grid_height_; }
    /// The u32 at 0x2344, raw.
    std::uint32_t outdoor_flag() const { return outdoor_flag_; }
    bool is_outdoor() const { return outdoor_flag_ == 1; }
    /// Names by index; a slot that does not start with a name character is "".
    const std::vector<std::string>& names() const { return names_; }
    /// The per-name defaults by name index (a later node for the same index wins).
    const std::map<int, MapDefault>& defaults() const { return defaults_; }
    /// Entities in walk order (cells row by row, then each cell's chain);
    /// skipped (0x08) blocks excluded.
    const std::vector<MapEntity>& entities() const { return entities_; }
    /// File offsets of blocks with flag 0x08, which DOS skips.
    const std::vector<int>& skipped_offsets() const { return skipped_offsets_; }
    /// True when the walk hit the "more blocks than the file can hold" bound.
    bool walk_cut() const { return walk_cut_; }

    /// The name in one 8-byte slot (cut at the first NUL), or "" when it does
    /// not look like one.
    static std::string slot_name(ByteSpan slot);

private:
    MapFile(std::vector<std::uint8_t> header, int grid_width, int grid_height,
            std::shared_ptr<const std::vector<std::uint32_t>> grid,
            std::vector<std::string> names, std::map<int, MapDefault> defaults,
            std::vector<MapEntity> entities, std::vector<int> skipped,
            bool walk_cut);

    static MapEntity read_entity(ByteSpan bytes, int eo, int cx, int cz,
                                 std::uint8_t flags, std::uint32_t next,
                                 const std::map<int, MapDefault>& defaults);

    static std::vector<std::string> read_names(ByteSpan bytes,
                                               const std::vector<MapEntity>& entities);

    std::vector<std::uint8_t> header_;
    std::uint32_t word0_ = 0;
    int grid_width_ = 0;
    int grid_height_ = 0;
    std::uint32_t outdoor_flag_ = 0;
    std::shared_ptr<const std::vector<std::uint32_t>> grid_;
    std::vector<std::string> names_;
    std::map<int, MapDefault> defaults_;
    std::vector<MapEntity> entities_;
    std::vector<int> skipped_offsets_;
    bool walk_cut_ = false;
    std::unordered_map<int, std::size_t> by_offset_;
};

}  // namespace skynet::formats
