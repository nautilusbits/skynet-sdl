#pragma once

// Port of SkyNet.Game/Terrain.cs: the outdoor ground — the WLD heightmap as one
// indexed mesh, cut in chunks of chunk_cells x chunk_cells cells drawn as ranges
// of it (so a chunk past the far clip is skipped), textured from one atlas of
// the TEXTURE.302 tiles: the whole ground is one texture and a few draws.
//
// As the Godot port builds it (wld_terrain.gd): each 256-unit cell takes one
// whole tile (layer 2 & 0x3F), turned by bits 6/7, its corners at the height
// curve of layer 0, split on the NW-SE diagonal; world x = col*256,
// z = row*256 - 65536 (Y up, -Z north). Each vertex carries the smooth normal of
// its corner (corner_normal(); the enhanced look reads it, the original
// ignores it).

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "retroeng/render/vertex.h"
#include "assets/texture_store.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class TextureBank;
class WldTerrain;
}

namespace skynet {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::Material;
using retroeng::render::MeshHandle;
using retroeng::render::Vertex;

/// A chunk's index range and bounds (box; the sphere round it).
struct TerrainChunk {
    int first = 0;
    int count = 0;
    Vec3 min;
    Vec3 max;

    Vec3 centre() const { return (min + max) / 2.0f; }
    float radius() const { return retroeng::distance(min, max) / 2.0f; }
};

/// The ground's vertices and indices, and its chunks as ranges of them.
struct TerrainGeometry {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<TerrainChunk> chunks;
};

/// Where the TEXTURE.302 tiles sit in the atlas: 8 x 8 slots of `slot` texels
/// (the largest tile), `side` texels across, each tile's own size.
struct AtlasLayout {
    int slot = 64;
    int side = 512;
    std::vector<std::pair<int, int>> sizes;
};

/// The cells to build (col, row, width, height); width or height 0 (or less):
/// the whole field.
struct TerrainCells {
    int col = 0;
    int row = 0;
    int width = 0;
    int height = 0;
};

class Terrain {
public:
    static constexpr int chunk_cells = 16;
    static constexpr int tile_bank = 302;
    static constexpr int tiles = 64;
    static constexpr int atlas_columns = 8;

    /// The ground of `cells` over `wld`.
    Terrain(retroeng::render::Renderer& renderer,
            const formats::WldTerrain& wld, TextureStore& textures,
            TextureHandle palette, TerrainCells cells = {});

    /// The ground of a baked `geometry`; the atlas is made from the data's
    /// TEXTURE.302.
    Terrain(retroeng::render::Renderer& renderer, TextureStore& textures,
            TextureHandle palette, TerrainGeometry geometry);

    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    /// The atlas layout of the tile bank (8 x 8 slots of the largest tile size,
    /// at least 64).
    static AtlasLayout layout(const formats::TextureBank* bank);

    /// The ground mesh of a WLD over `cells` with the atlas `layout` (no GPU).
    static TerrainGeometry build(const formats::WldTerrain& wld,
                                 const AtlasLayout& layout,
                                 TerrainCells cells = {});

    /// The ground mesh of `cells` (see the constructor) over corner heights
    /// `height(col, row)` and layer-2 bytes `layer2(col, row)`, the tiles' atlas
    /// slots from `sizes`, `slot` and `side`; every vertex carries its
    /// corner_normal().
    static TerrainGeometry geometry(const std::function<double(int, int)>& height,
                                    const std::function<int(int, int)>& layer2,
                                    const std::vector<std::pair<int, int>>& sizes,
                                    int slot, int side, TerrainCells cells);

    /// The smooth ground normal at corner (col, row): central differences of
    /// the corner heights (one-sided at the field's edge), so it depends on the
    /// heightfield alone, not on the NW-SE split or on which cell or chunk the
    /// vertex belongs to; flat ground is +Y. Row grows southward (+Z), col
    /// eastward (+X).
    static Vec3 corner_normal(const std::function<double(int, int)>& height,
                              int col, int row);

    int chunk_count() const { return static_cast<int>(chunks_.size()); }
    int triangles() const { return triangles_; }
    const std::vector<TerrainChunk>& chunks() const { return chunks_; }

    const Material& material() const { return material_; }

    /// The ground's material: lit, casting and receiving the sun's shadow. Its
    /// 256-unit triangles are shaded by the smooth corner normals; the dark
    /// bands their faceted shadow drew along the cell edges are faded by the
    /// lighting's ShadowTerminator::Fade. (Private in C#; tests read it.)
    static Material ground_material(retroeng::render::TextureHandle texture,
                                    retroeng::render::TextureHandle palette);

    /// Queues the chunks that reach within `far` of the eye; returns how many.
    /// `material`: drawn with this instead of the ground's own (the automap's
    /// unfogged one).
    int draw(retroeng::render::Renderer& renderer, const Vec3& eye, float far,
             const std::optional<Material>& material = std::nullopt);

private:
    MeshHandle mesh_;
    std::vector<TerrainChunk> chunks_;
    Material material_;
    int triangles_ = 0;
};

}  // namespace skynet
