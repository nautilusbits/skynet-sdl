// Port of SkyNet.Game/Baking/MapGround.cs.

#include "world/baking/map_ground.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

#include "formats/md5.h"

#include "world/baking/block_bytes.h"

namespace skynet::baking {
namespace {

std::string md5_of_text(const std::string& text) {
    return formats::md5_hex(formats::ByteSpan(
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

bool little_endian_host() {
    const std::uint16_t probe = 1;
    return *reinterpret_cast<const std::uint8_t*>(&probe) == 1;
}

}  // namespace

const char* MapGround::map_ground_tool_version() { return "1"; }

MapGround::MapGround(std::string key, std::vector<BlockInput> inputs,
                     std::vector<retroeng::render::Vertex> vertices)
    : key_(std::move(key)),
      inputs_(std::move(inputs)),
      vertices_(std::move(vertices)) {}

std::string MapGround::key_of(const std::string& wld_md5,
                              const std::string& tiles_md5) {
    return md5_of_text("mapground " + std::to_string(format_version) + " tool " +
                       map_ground_tool_version() + "\n" + tiles_input + "=" +
                       tiles_md5 + "\n" + wld_input + "=" + wld_md5 + "\n");
}

std::vector<MapGround::ChunkRect> MapGround::chunks(const TerrainCells& cells) {
    const int c0 = std::max(cells.col, 0);
    const int r0 = std::max(cells.row, 0);
    const int c1 = cells.width <= 0 || cells.height <= 0
                       ? formats::WldTerrain::grid_w - 1
                       : std::min(cells.col + cells.width,
                                  formats::WldTerrain::grid_w - 1);
    const int r1 = cells.width <= 0 || cells.height <= 0
                       ? formats::WldTerrain::grid_h - 1
                       : std::min(cells.row + cells.height,
                                  formats::WldTerrain::grid_h - 1);

    std::vector<ChunkRect> out;
    for (int cr = r0; cr < r1; cr += Terrain::chunk_cells) {
        for (int cc = c0; cc < c1; cc += Terrain::chunk_cells) {
            ChunkRect rect;
            rect.c0 = cc;
            rect.r0 = cr;
            rect.c1 = std::min(cc + Terrain::chunk_cells, c1);
            rect.r1 = std::min(cr + Terrain::chunk_cells, r1);
            out.push_back(rect);
        }
    }
    return out;
}

MapGround MapGround::build(const formats::WldTerrain& wld,
                           const AtlasLayout& layout,
                           const std::string& wld_md5,
                           const std::string& tiles_md5) {
    const TerrainGeometry full = Terrain::build(wld, layout, TerrainCells{});
    const std::size_t expected =
        static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows) * 4;
    if (full.vertices.size() != expected) {
        throw std::runtime_error(
            "The ground has " + std::to_string(full.vertices.size()) +
            " vertices, not " + std::to_string(expected) + ".");
    }

    std::vector<Vertex> vertices(full.vertices.size());
    std::size_t at = 0;
    for (const ChunkRect& rect : chunks(TerrainCells{})) {
        const std::size_t run =
            static_cast<std::size_t>(rect.c1 - rect.c0) * 4;
        for (int row = rect.r0; row < rect.r1; ++row) {
            const std::size_t to =
                (static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) +
                 static_cast<std::size_t>(rect.c0)) *
                4;
            std::copy_n(full.vertices.begin() + static_cast<std::ptrdiff_t>(at),
                        static_cast<std::ptrdiff_t>(run),
                        vertices.begin() + static_cast<std::ptrdiff_t>(to));
            at += run;
        }
    }

    std::vector<BlockInput> inputs;
    inputs.push_back(BlockInput{tiles_input, tiles_md5});
    inputs.push_back(BlockInput{wld_input, wld_md5});
    return MapGround(key_of(wld_md5, tiles_md5), std::move(inputs),
                     std::move(vertices));
}

TerrainGeometry MapGround::crop(const TerrainCells& cells) const {
    const std::vector<ChunkRect> rects = chunks(cells);
    std::size_t total = 0;
    for (const ChunkRect& rect : rects) {
        total += static_cast<std::size_t>(rect.c1 - rect.c0) *
                 static_cast<std::size_t>(rect.r1 - rect.r0);
    }

    TerrainGeometry geometry;
    geometry.vertices.resize(total * 4);
    geometry.indices.resize(total * 6);
    geometry.chunks.reserve(rects.size());

    std::size_t at = 0;
    std::size_t index = 0;
    for (const ChunkRect& rect : rects) {
        const std::size_t first = index;
        Vec3 min(std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max());
        Vec3 max(std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest());
        const std::size_t run =
            static_cast<std::size_t>(rect.c1 - rect.c0) * 4;
        for (int row = rect.r0; row < rect.r1; ++row) {
            const std::size_t from =
                (static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) +
                 static_cast<std::size_t>(rect.c0)) *
                4;
            std::copy_n(vertices_.begin() + static_cast<std::ptrdiff_t>(from),
                        static_cast<std::ptrdiff_t>(run),
                        geometry.vertices.begin() +
                            static_cast<std::ptrdiff_t>(at));
            for (std::size_t k = at; k < at + run; ++k) {
                const Vec3& p = geometry.vertices[k].position;
                min.x = std::min(min.x, p.x);
                min.y = std::min(min.y, p.y);
                min.z = std::min(min.z, p.z);
                max.x = std::max(max.x, p.x);
                max.y = std::max(max.y, p.y);
                max.z = std::max(max.z, p.z);
            }

            for (std::uint32_t v = static_cast<std::uint32_t>(at);
                 v < at + run; v += 4) {
                geometry.indices[index++] = v;
                geometry.indices[index++] = v + 1;
                geometry.indices[index++] = v + 2;
                geometry.indices[index++] = v;
                geometry.indices[index++] = v + 2;
                geometry.indices[index++] = v + 3;
            }
            at += run;
        }

        if (index > first) {
            TerrainChunk chunk;
            chunk.first = static_cast<int>(first);
            chunk.count = static_cast<int>(index - first);
            chunk.min = min;
            chunk.max = max;
            geometry.chunks.push_back(chunk);
        }
    }
    return geometry;
}

// ---- The entry: header, key, inputs, vertices ----

std::vector<std::uint8_t> MapGround::to_bytes() const {
    if (!little_endian_host()) {
        throw std::runtime_error(
            "Map grounds are written on little-endian hosts only.");
    }

    detail::ByteWriter w;
    w.magic(magic);
    w.u16(static_cast<std::uint16_t>(format_version));
    w.u16(static_cast<std::uint16_t>(header_size));
    w.i32(columns);
    w.i32(rows);
    w.zeros(static_cast<std::size_t>(header_size) - 16);
    w.str(key_);
    w.i32(static_cast<std::int32_t>(inputs_.size()));
    for (const BlockInput& input : inputs_) {
        w.str(input.name);
        w.str(input.md5);
    }

    w.i32(static_cast<std::int32_t>(vertices_.size()));
    w.raw(formats::ByteSpan(
        reinterpret_cast<const std::uint8_t*>(vertices_.data()),
        vertices_.size() * sizeof(Vertex)));
    return w.take();
}

MapGround MapGround::read(formats::ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(header_size) ||
        std::memcmp(bytes.data, magic, 4) != 0) {
        throw std::runtime_error("Not a map ground.");
    }

    const std::uint16_t version = formats::read_u16(bytes, 4);
    if (version != format_version) {
        throw std::runtime_error(
            "Map ground version " + std::to_string(version) +
            ", this build reads " + std::to_string(format_version) + ".");
    }

    if (formats::read_i32(bytes, 8) != columns ||
        formats::read_i32(bytes, 12) != rows) {
        throw std::runtime_error("Map ground: not a field of this size.");
    }

    try {
        detail::ByteReader r(bytes.slice(static_cast<std::size_t>(header_size)));
        const std::string key = r.str();
        const int input_count = r.count_of_bytes();
        std::vector<BlockInput> inputs;
        inputs.reserve(static_cast<std::size_t>(input_count));
        for (int i = 0; i < input_count; ++i) {
            BlockInput input;
            input.name = r.str();
            input.md5 = r.str();
            inputs.push_back(std::move(input));
        }

        const int vertex_count = r.count_of_bytes();
        const std::size_t expected =
            static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows) * 4;
        if (static_cast<std::size_t>(vertex_count) != expected) {
            throw std::runtime_error(
                "Map ground: not four vertices per cell.");
        }

        const formats::ByteSpan raw =
            r.raw(static_cast<std::size_t>(vertex_count) * sizeof(Vertex));
        std::vector<Vertex> vertices(static_cast<std::size_t>(vertex_count));
        std::memcpy(vertices.data(), raw.data, raw.size);
        return MapGround(key, std::move(inputs), std::move(vertices));
    } catch (const detail::BadCount&) {
        throw std::runtime_error("Map ground: a bad count.");
    } catch (const detail::CutShort&) {
        throw std::runtime_error("Map ground: cut short.");
    }
}

}  // namespace skynet::baking
