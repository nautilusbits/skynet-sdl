#pragma once

// Port of SkyNet.Formats/WldFile.cs: WLD.NNN as an editable container. The
// four raw byte layers (layer 2 as stored, before the load-time smoothing
// WldTerrain::parse runs) are held alongside the source file, and write()
// patches them back into it, so every byte the format does not explain
// (header, the block at 0xA0, chunk headers, trailing bytes) survives: an
// unedited file writes back byte for byte.

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "formats/bytes.h"
#include "formats/wld_terrain.h"

namespace skynet::formats {

class WldFile {
public:
    static constexpr int chunk_cells = WldTerrain::chunk_cells;
    static constexpr int layer_count = 4;

    /// Reads a WLD; nullopt when it is shorter than its chunk table, a chunk
    /// count is 0 or above 64, or a chunk lies past the end of the file.
    static std::optional<WldFile> read(ByteSpan bytes);

    /// A new, flat file of width x height corners (multiples of chunk_cells,
    /// 256 x 256 by default), laid out as the shipped files are.
    static WldFile create(int width = WldTerrain::grid_w,
                          int height = WldTerrain::grid_h);

    /// A copy that shares nothing with this one.
    WldFile clone() const;

    int chunks_x() const { return chunks_x_; }
    int chunks_y() const { return chunks_y_; }
    /// Corners per row (columns).
    int width() const { return chunks_x_ * chunk_cells; }
    /// Rows of corners; row 0 is the north edge.
    int height() const { return chunks_y_ * chunk_cells; }

    /// The byte of `layer` at corner / cell (col, row); 0 outside.
    std::uint8_t get(WldLayer layer, int col, int row) const;
    /// Sets the byte of `layer` at (col, row); ignored outside.
    void set(WldLayer layer, int col, int row, std::uint8_t value);

    /// A whole layer, row-major (row * width() + col), live: writes go into the
    /// file.
    std::vector<std::uint8_t>& layer(WldLayer layer);
    const std::vector<std::uint8_t>& layer(WldLayer layer) const;

    /// The file: the source bytes with the layers written into their chunks.
    std::vector<std::uint8_t> write() const;

private:
    static constexpr int chunk_layer_bytes = chunk_cells * chunk_cells;
    static constexpr int chunk_bytes =
        WldTerrain::chunk_header_size + layer_count * chunk_layer_bytes;
    static constexpr int chunks_x_offset = 4;
    static constexpr int chunks_y_offset = 8;
    // A new file's constants, as every shipped file without a trailer has them
    // (WLD.601).
    static constexpr int first_chunk_offset = 0x4A0;
    static constexpr int mark_offset = 0xA0;
    static constexpr std::uint32_t magic = 0x10;
    static constexpr std::uint32_t mark_value = 0x7F501E19;
    static constexpr std::uint16_t chunk_tags[4] = {0x868, 0x238, 0x51C, 0x00A};

    WldFile(std::vector<std::uint8_t> source, int chunks_x, int chunks_y,
            std::vector<int> chunk_offsets, std::vector<std::vector<std::uint8_t>> layers)
        : source_(std::move(source)),
          chunks_x_(chunks_x),
          chunks_y_(chunks_y),
          chunk_offsets_(std::move(chunk_offsets)),
          layers_(std::move(layers)) {}

    bool inside(int col, int row) const {
        return col >= 0 && col < width() && row >= 0 && row < height();
    }
    /// Every 128-byte row of every chunk layer: (layer, offset in the file,
    /// offset in the layer grid).
    void for_each_chunk_row(
        const std::function<void(int, std::size_t, std::size_t)>& row);
    void for_each_chunk_row(
        const std::function<void(int, std::size_t, std::size_t)>& row) const;
    static std::vector<std::vector<std::uint8_t>> new_layers(int chunks_x,
                                                             int chunks_y);

    std::vector<std::uint8_t> source_;
    int chunks_x_ = 0;
    int chunks_y_ = 0;
    std::vector<int> chunk_offsets_;
    std::vector<std::vector<std::uint8_t>> layers_;
};

}  // namespace skynet::formats
