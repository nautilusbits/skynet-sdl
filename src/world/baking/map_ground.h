#pragma once

// Port of SkyNet.Game/Baking/MapGround.cs: the ground layer of the map blocks
// (docs/formats/map-block.md), the whole heightmap field of one WLD as the
// ground's vertices, four per cell, row by row. It depends only on the WLD and
// the ground's tiles (TEXTURE.302), so every map standing on the same WLD (the
// variant maps: WLD.216 = WLD.217, WLD.230 = WLD.234 = WLD.235...) shares one
// entry, named by the hash of those inputs (key()). A block keeps only its crop
// (the cells it builds) and the entry's path; crop() cuts the block's ground out
// of the field exactly as Terrain::geometry() builds it (same vertices, indices
// and chunks).

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "formats/bytes.h"
#include "formats/wld_terrain.h"
#include "world/baking/block_input.h"
#include "world/terrain.h"

namespace skynet::baking {

/// The ground layer of one WLD.
class MapGround {
public:
    static constexpr int format_version = 1;
    static constexpr const char* magic = "SNMG";
    static constexpr int header_size = 32;

    /// The input names of a ground (not map-specific: one ground serves every
    /// map on that WLD).
    static constexpr const char* wld_input = "WLD";
    static constexpr const char* tiles_input = "TEXTURE.302";

    /// The heightmap's cells across and down (the field Terrain builds: one
    /// less than the corners).
    static constexpr int columns = formats::WldTerrain::grid_w - 1;
    static constexpr int rows = formats::WldTerrain::grid_h - 1;

    MapGround(std::string key, std::vector<BlockInput> inputs,
              std::vector<retroeng::render::Vertex> vertices);

    /// The MD5 (hex) of the versions and the inputs: the entry's name.
    const std::string& key() const { return key_; }

    /// The WLD's and the tiles' MD5s (names wld_input, tiles_input).
    const std::vector<BlockInput>& inputs() const { return inputs_; }

    /// Four vertices per cell (NW, NE, SE, SW), cells row by row over the whole
    /// field.
    const std::vector<retroeng::render::Vertex>& vertices() const {
        return vertices_;
    }

    std::string path() const { return path_of(key_); }
    std::string source_hash() const { return source_hash_of(key_); }

    /// A ground's path inside the system mod or a mod.
    static std::string path_of(const std::string& key) {
        return "maps/ground/" + key + ".ground";
    }

    static std::string source_hash_of(const std::string& key) {
        return "mapground " + std::to_string(format_version) + " tool " +
               map_ground_tool_version() + " md5 " + key;
    }

    /// The key of the ground of a WLD and tile bank with these MD5s.
    static std::string key_of(const std::string& wld_md5,
                              const std::string& tiles_md5);

    /// The ground of `wld` over the tiles of `layout` (Terrain::build of the
    /// whole field, reordered row by row).
    static MapGround build(const formats::WldTerrain& wld,
                           const AtlasLayout& layout,
                           const std::string& wld_md5,
                           const std::string& tiles_md5);

    /// The ground of `cells` (an empty rectangle: the whole field), as
    /// Terrain::geometry builds it: chunk by chunk, each chunk's cells row by
    /// row, four vertices and two triangles per cell, each chunk's box over its
    /// corners.
    TerrainGeometry crop(const TerrainCells& cells) const;

    // ---- The entry: header, key, inputs, vertices ----

    std::vector<std::uint8_t> to_bytes() const;

    /// The ground in `bytes`; std::runtime_error when it is not a ground of
    /// this version or is cut short.
    static MapGround read(formats::ByteSpan bytes);

private:
    /// The baker's tool version (MapBaker::tool_version, "1"): a ground baked
    /// by another tool is another ground.
    static const char* map_ground_tool_version();

    /// One chunk's cell rectangle [c0, c1) x [r0, r1), in Terrain::geometry's
    /// order (the same clamping of the rectangle).
    struct ChunkRect {
        int c0 = 0;
        int r0 = 0;
        int c1 = 0;
        int r1 = 0;
    };
    // The chunks' rectangles; within a chunk the cells go row by row.
    static std::vector<ChunkRect> chunks(const TerrainCells& cells);

    std::string key_;
    std::vector<BlockInput> inputs_;
    std::vector<retroeng::render::Vertex> vertices_;
};

}  // namespace skynet::baking
