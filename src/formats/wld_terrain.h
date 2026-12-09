#pragma once

// Port of SkyNet.Formats/WldTerrain.cs: WLD.NNN, the outdoor terrain (one
// 256x256 heightmap in four byte layers, stored as 2x2 chunks of 128x128
// cells), with the two load-time material passes.

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// A WLD byte layer (docs/formats/wld.md, "Layers").
enum class WldLayer {
    /// Bits 0-6: height curve index; bit 7: the "non-planar" flag.
    Height = 0,
    /// Bits 2-7: decoration spawn type (not ported).
    Decoration = 1,
    /// Bits 0-5: TEXTURE.302 tile; bit 6: turn 90 degrees, bit 7: turn 180.
    Tile = 2,
    /// Unknown; zero in every shipped file.
    Unknown = 3,
};

class WldTerrain {
public:
    static constexpr int chunk_table_offset = 0x90;
    static constexpr int chunk_header_size = 22;
    static constexpr int chunk_cells = 128;
    static constexpr int grid_w = 256;
    static constexpr int grid_h = 256;
    static constexpr int layer_bytes = grid_w * grid_h;
    static constexpr double world_per_cell = 256.0;
    /// World Z at row 0 (row N is at Z = k - N*256).
    static constexpr double z_flip_k = grid_h * world_per_cell;

    /// The 128-entry height curve, world units, Y up.
    static const std::array<std::int16_t, 128>& height_curve();

    /// 4x4 material transition matrix, index nb*4 + centre.
    static const std::array<std::uint8_t, 16>& material_blend();

    /// Material remap LUT: 0..3 base group, 0xFF skip.
    static const std::array<std::uint8_t, 64>& material_remap();

    /// 2x2 corner coalesce LUT (legacy DAT_00116200), index
    /// (TL<<4)|(BL<<2)|TR|(BR<<6). As the code reads it: 0xFE = copy TR onto
    /// BR and redo the cell, 0xFF = no change. (The Godot table comment says
    /// the opposite; its code and the format notes agree with this.)
    static const std::array<std::uint8_t, 256>& coalesce_tile();

    /// TEXTURE.302 tiles that are water (outdoor lakes are painted, not marked).
    static const std::array<std::uint8_t, 3>& water_materials();

    /// Parses and reassembles the four layers; nullopt when the file is shorter
    /// than 0x90 + 16, the chunk counts are not 1..4, the grid is not 256x256,
    /// or the chunk table is cut off. A chunk layer past the end of the file
    /// (and the ones after it) stays zero.
    static std::optional<WldTerrain> parse(ByteSpan bytes, bool smooth = true);

    /// DOS's load-time passes on the layer-2 buffer, both in place and in scan
    /// order, so a rewritten cell feeds the cells after it.
    static void smooth_materials(std::vector<std::uint8_t>& layer2);

    /// Layer 0..3, 65536 bytes, index row*256 + col.
    const std::vector<std::uint8_t>& layer(int layer) const {
        return layers_[static_cast<std::size_t>(layer)];
    }

    /// Layers that lay (wholly or partly) past the end of the file and were
    /// left zero.
    int missing_chunk_layers() const { return missing_chunk_layers_; }

    /// Layer byte at (col, row); 0 outside the grid or for a bad layer.
    int sample_byte(int layer, int col, int row) const;

    /// Corner height at (col, row) in world units (Y up).
    double corner_height(int col, int row) const;

    /// Heightmap (col, row) under world (x, DOS z): truncate toward zero, then
    /// mask with 0xFF, as DOS's >> 8 & 0xFF wraps positions outside the field.
    static std::pair<int, int> cell_for_world(double wx, double wz);

    /// The drawn ground height at world (x, DOS z): two planes per cell split
    /// NW-SE; local u east, v south in [0, 1); u >= v takes the NW-NE-SE
    /// plane. Corners past the last row or column clamp to it.
    double height_at(double wx, double wz) const;

    /// True when the tile under world (x, DOS z) is a water tile (58, 59, 61).
    bool is_water_at(double wx, double wz) const;

    /// The 256x256 corner heights in world units, row-major (row 0 = north).
    std::vector<float> height_grid() const;

private:
    WldTerrain(std::array<std::vector<std::uint8_t>, 4> layers,
               int missing)
        : layers_(std::move(layers)), missing_chunk_layers_(missing) {}

    std::array<std::vector<std::uint8_t>, 4> layers_;
    int missing_chunk_layers_ = 0;
};

}  // namespace skynet::formats
