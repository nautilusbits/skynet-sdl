#include "formats/wld_file.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

#include "formats/wld_terrain.h"

namespace skynet::formats {
namespace {

void write_u16(std::vector<std::uint8_t>& bytes, std::size_t at,
               std::uint16_t value) {
    bytes[at] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t at,
               std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes[at + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF);
    }
}

}  // namespace

std::optional<WldFile> WldFile::read(ByteSpan bytes) {
    constexpr std::uint32_t max_chunks = 64;
    if (bytes.size < static_cast<std::size_t>(WldTerrain::chunk_table_offset)) {
        return std::nullopt;
    }

    const std::uint32_t cx = read_u32(bytes, chunks_x_offset);
    const std::uint32_t cy = read_u32(bytes, chunks_y_offset);
    if (cx == 0 || cx > max_chunks || cy == 0 || cy > max_chunks) {
        return std::nullopt;
    }

    const int chunks_x = static_cast<int>(cx);
    const int chunks_y = static_cast<int>(cy);
    std::vector<int> offsets(static_cast<std::size_t>(chunks_x) * chunks_y);
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        const std::size_t at =
            static_cast<std::size_t>(WldTerrain::chunk_table_offset) + i * 4;
        if (at + 4 > bytes.size) {
            return std::nullopt;
        }
        const std::uint32_t off = read_u32(bytes, at);
        if (static_cast<std::int64_t>(off) + chunk_bytes >
            static_cast<std::int64_t>(bytes.size)) {
            return std::nullopt;
        }
        offsets[i] = static_cast<int>(off);
    }

    WldFile file(bytes.to_vector(), chunks_x, chunks_y, std::move(offsets),
                 new_layers(chunks_x, chunks_y));
    file.for_each_chunk_row(
        [&file](int layer, std::size_t from, std::size_t to) {
            std::memcpy(file.layers_[static_cast<std::size_t>(layer)].data() + to,
                        file.source_.data() + from,
                        static_cast<std::size_t>(chunk_cells));
        });
    return file;
}

WldFile WldFile::create(int width, int height) {
    if (width <= 0 || height <= 0 || width % chunk_cells != 0 ||
        height % chunk_cells != 0) {
        throw std::invalid_argument(std::to_string(width) + " x " +
                                    std::to_string(height) +
                                    ": not a multiple of " +
                                    std::to_string(chunk_cells));
    }

    const int chunks_x = width / chunk_cells;
    const int chunks_y = height / chunk_cells;
    const int count = chunks_x * chunks_y;

    // Header (+0x10 points at the mark), chunk table, the mark at 0xA0 (after
    // the table when the table reaches it), chunks.
    const int table_end = WldTerrain::chunk_table_offset + count * 4;
    const int mark = std::max(static_cast<int>(mark_offset), table_end);
    const int first = std::max(static_cast<int>(first_chunk_offset), mark + 4);
    std::vector<std::uint8_t> bytes(
        static_cast<std::size_t>(first) +
        static_cast<std::size_t>(count) * chunk_bytes,
        0);
    write_u32(bytes, 0, magic);
    write_u32(bytes, chunks_x_offset, static_cast<std::uint32_t>(chunks_x));
    write_u32(bytes, chunks_y_offset, static_cast<std::uint32_t>(chunks_y));
    write_u32(bytes, 0x10, static_cast<std::uint32_t>(mark));
    write_u32(bytes, 0x14, 1);
    write_u32(bytes, 0x18, WldTerrain::chunk_header_size);
    write_u32(bytes, static_cast<std::size_t>(mark), mark_value);

    std::vector<int> offsets(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const int offset = first + i * chunk_bytes;
        offsets[static_cast<std::size_t>(i)] = offset;
        write_u32(bytes,
                  static_cast<std::size_t>(WldTerrain::chunk_table_offset) +
                      static_cast<std::size_t>(i) * 4,
                  static_cast<std::uint32_t>(offset));

        // Chunk header: a tag, 0x12E at +6, 1 at +8 (meaning unknown; copied
        // from WLD.601).
        write_u16(bytes, static_cast<std::size_t>(offset),
                  chunk_tags[i % 4]);
        write_u16(bytes, static_cast<std::size_t>(offset) + 6, 0x12E);
        bytes[static_cast<std::size_t>(offset) + 8] = 1;
    }

    return WldFile(std::move(bytes), chunks_x, chunks_y, std::move(offsets),
                   new_layers(chunks_x, chunks_y));
}

WldFile WldFile::clone() const {
    std::vector<std::vector<std::uint8_t>> layers;
    layers.reserve(layers_.size());
    for (const std::vector<std::uint8_t>& layer : layers_) {
        layers.push_back(layer);
    }
    return WldFile(source_, chunks_x_, chunks_y_, chunk_offsets_,
                   std::move(layers));
}

std::uint8_t WldFile::get(WldLayer layer, int col, int row) const {
    return inside(col, row)
               ? layers_[static_cast<std::size_t>(layer)]
                         [static_cast<std::size_t>(row) * width() +
                          static_cast<std::size_t>(col)]
               : 0;
}

void WldFile::set(WldLayer layer, int col, int row, std::uint8_t value) {
    if (inside(col, row)) {
        layers_[static_cast<std::size_t>(layer)]
               [static_cast<std::size_t>(row) * width() +
                static_cast<std::size_t>(col)] = value;
    }
}

std::vector<std::uint8_t>& WldFile::layer(WldLayer layer) {
    return layers_[static_cast<std::size_t>(layer)];
}

const std::vector<std::uint8_t>& WldFile::layer(WldLayer layer) const {
    return layers_[static_cast<std::size_t>(layer)];
}

std::vector<std::uint8_t> WldFile::write() const {
    std::vector<std::uint8_t> bytes = source_;
    for_each_chunk_row(
        [this, &bytes](int layer, std::size_t file_offset,
                       std::size_t grid_offset) {
            std::memcpy(bytes.data() + file_offset,
                        layers_[static_cast<std::size_t>(layer)].data() +
                            grid_offset,
                        static_cast<std::size_t>(chunk_cells));
        });
    return bytes;
}

std::vector<std::vector<std::uint8_t>> WldFile::new_layers(int chunks_x,
                                                           int chunks_y) {
    const std::size_t size = static_cast<std::size_t>(chunks_x) *
                             static_cast<std::size_t>(chunks_y) *
                             chunk_layer_bytes;
    return {std::vector<std::uint8_t>(size), std::vector<std::uint8_t>(size),
            std::vector<std::uint8_t>(size), std::vector<std::uint8_t>(size)};
}

void WldFile::for_each_chunk_row(
    const std::function<void(int, std::size_t, std::size_t)>& row) {
    for (int layer = 0; layer < layer_count; ++layer) {
        for (int cy = 0; cy < chunks_y_; ++cy) {
            for (int cx = 0; cx < chunks_x_; ++cx) {
                const std::int64_t data =
                    static_cast<std::int64_t>(
                        chunk_offsets_[static_cast<std::size_t>(cy) *
                                           static_cast<std::size_t>(chunks_x_) +
                                       static_cast<std::size_t>(cx)]) +
                    WldTerrain::chunk_header_size +
                    static_cast<std::int64_t>(layer) * chunk_layer_bytes;
                for (int r = 0; r < chunk_cells; ++r) {
                    row(layer,
                        static_cast<std::size_t>(data + r * chunk_cells),
                        static_cast<std::size_t>(cy * chunk_cells + r) *
                                static_cast<std::size_t>(width()) +
                            static_cast<std::size_t>(cx) * chunk_cells);
                }
            }
        }
    }
}

void WldFile::for_each_chunk_row(
    const std::function<void(int, std::size_t, std::size_t)>& row) const {
    // Same walk as the non-const overload; the callbacks only read.
    const_cast<WldFile*>(this)->for_each_chunk_row(row);
}

}  // namespace skynet::formats
