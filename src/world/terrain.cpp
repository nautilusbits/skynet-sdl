#include "world/terrain.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <utility>

#include "retroeng/render/renderer.h"
#include "retroeng/render/srgb.h"
#include "formats/palette.h"
#include "assets/level_draw.h"
#include "formats/texture_bank.h"
#include "formats/wld_terrain.h"
#include "assets/mods/mod_content.h"

namespace skynet {

namespace {

using retroeng::render::Bounds;
using retroeng::render::Renderer;

struct HdAtlas {
    int side = 0;
    std::vector<std::uint8_t> rgba;
    std::optional<std::vector<std::uint8_t>> relief;
};

/// A relief layer of `texels` facing straight out, as rough as can be (the
/// normal (0, 0, 1) as the sRGB decode gives it back, roughness 1).
std::vector<std::uint8_t> flat_relief(int texels) {
    std::vector<std::uint8_t> relief(static_cast<std::size_t>(texels) * 4, 0);
    const std::uint8_t half = retroeng::render::srgb::from_linear(128.0f / 255.0f);
    for (std::size_t i = 0; i < relief.size(); i += 4) {
        relief[i] = half;
        relief[i + 1] = half;
        relief[i + 2] = 255;
        relief[i + 3] = 255;
    }
    return relief;
}

/// The atlas from the tiles' HD textures (TextureStore::hd_image_for), all at
/// one scale; nullopt unless every tile has one. With a relief atlas when any
/// tile has relief maps (the rest flat).
std::optional<HdAtlas> hd_atlas(TextureStore& textures,
                                const formats::TextureBank* bank, int slot,
                                int side) {
    if (bank == nullptr) {
        return std::nullopt;
    }

    int scale = 0;
    std::optional<HdAtlas> atlas;
    const int tile_count =
        std::min(Terrain::tiles, static_cast<int>(bank->records().size()));
    for (int t = 0; t < tile_count; ++t) {
        const formats::TextureRecord& r =
            bank->records()[static_cast<std::size_t>(t)];
        if (r.is_empty()) {
            continue;
        }

        std::optional<TextureStore::HdImage> hd = textures.hd_image_for(
            Terrain::tile_bank, t, true, r.width, r.height);
        if (!hd || (scale != 0 && hd->width != r.width * scale)) {
            return std::nullopt;
        }

        if (!atlas) {
            scale = hd->width / r.width;
            const int hd_side = side * scale;
            atlas = HdAtlas{hd_side,
                            std::vector<std::uint8_t>(
                                static_cast<std::size_t>(hd_side) * hd_side * 4,
                                0),
                            std::nullopt};
            for (std::size_t i = 3; i < atlas->rgba.size(); i += 4) {
                atlas->rgba[i] = 255;
            }
        }

        const int ax = t % Terrain::atlas_columns * slot * scale;
        const int ay = t / Terrain::atlas_columns * slot * scale;
        for (int y = 0; y < r.height * scale; ++y) {
            std::copy_n(
                hd->rgba.begin() +
                    static_cast<std::ptrdiff_t>(y) * hd->width * 4,
                static_cast<std::size_t>(hd->width) * 4,
                atlas->rgba.begin() +
                    static_cast<std::ptrdiff_t>((ay + y) * atlas->side + ax) *
                        4);
        }

        if (hd->relief) {
            if (!atlas->relief) {
                atlas->relief = flat_relief(atlas->side * atlas->side);
            }

            for (int y = 0; y < r.height * scale; ++y) {
                std::copy_n(
                    hd->relief->begin() +
                        static_cast<std::ptrdiff_t>(y) * hd->width * 4,
                    static_cast<std::size_t>(hd->width) * 4,
                    atlas->relief->begin() +
                        static_cast<std::ptrdiff_t>((ay + y) * atlas->side +
                                                    ax) *
                            4);
            }
        }

        // Copied into the atlas: the tile's own pixels are not needed after the
        // load (Terrain.cs: ModContent.Handed).
        mods::ModContent::handed(Terrain::tile_bank, t, true);
    }

    return atlas;
}

}  // namespace

AtlasLayout Terrain::layout(const formats::TextureBank* bank) {
    int slot = 64;
    if (bank != nullptr) {
        for (const formats::TextureRecord& r : bank->records()) {
            slot = std::max(slot, std::max(r.width, r.height));
        }
    }

    AtlasLayout result;
    result.slot = slot;
    result.side = slot * atlas_columns;
    result.sizes.resize(tiles, std::pair<int, int>{1, 1});
    for (int t = 0; t < tiles; ++t) {
        const formats::TextureRecord* r =
            bank != nullptr && t < static_cast<int>(bank->records().size())
                ? &bank->records()[static_cast<std::size_t>(t)]
                : nullptr;
        result.sizes[static_cast<std::size_t>(t)] =
            r == nullptr || r->is_empty() ? std::pair<int, int>{1, 1}
                                          : std::pair<int, int>{r->width, r->height};
    }
    return result;
}

TerrainGeometry Terrain::build(const formats::WldTerrain& wld,
                               const AtlasLayout& atlas,
                               TerrainCells cells) {
    return geometry(
        [&wld](int col, int row) { return wld.corner_height(col, row); },
        [&wld](int col, int row) { return wld.sample_byte(2, col, row); },
        atlas.sizes, atlas.slot, atlas.side, cells);
}

Vec3 Terrain::corner_normal(const std::function<double(int, int)>& height,
                            int col, int row) {
    const int cw = std::max(col - 1, 0);
    const int ce = std::min(col + 1, formats::WldTerrain::grid_w - 1);
    const int rn = std::max(row - 1, 0);
    const int rs = std::min(row + 1, formats::WldTerrain::grid_h - 1);
    const double dx =
        ce > cw ? (height(ce, row) - height(cw, row)) /
                      ((ce - cw) * formats::WldTerrain::world_per_cell)
                : 0.0;
    const double dz =
        rs > rn ? (height(col, rs) - height(col, rn)) /
                      ((rs - rn) * formats::WldTerrain::world_per_cell)
                : 0.0;
    return Vec3{static_cast<float>(-dx), 1.0f, static_cast<float>(-dz)}
        .normalized();
}

TerrainGeometry Terrain::geometry(
    const std::function<double(int, int)>& height,
    const std::function<int(int, int)>& layer2,
    const std::vector<std::pair<int, int>>& sizes, int slot, int side,
    TerrainCells cells) {
    const int c0 = std::max(cells.col, 0);
    const int r0 = std::max(cells.row, 0);
    const int c1 =
        cells.width <= 0 || cells.height <= 0
            ? formats::WldTerrain::grid_w - 1
            : std::min(cells.col + cells.width,
                       formats::WldTerrain::grid_w - 1);
    const int r1 =
        cells.width <= 0 || cells.height <= 0
            ? formats::WldTerrain::grid_h - 1
            : std::min(cells.row + cells.height,
                       formats::WldTerrain::grid_h - 1);

    // One normal per heightfield corner, shared by the (up to four) cells and
    // chunks meeting there.
    std::map<std::pair<int, int>, std::uint32_t> normals;
    auto normal = [&](int col, int row) {
        const std::pair<int, int> key{col, row};
        auto found = normals.find(key);
        if (found == normals.end()) {
            found = normals
                        .emplace(key, retroeng::render::Vertex::pack_normal(
                                          corner_normal(height, col, row)))
                        .first;
        }
        return found->second;
    };

    TerrainGeometry result;
    constexpr float z_flip = static_cast<float>(formats::WldTerrain::z_flip_k);
    const float huge = std::numeric_limits<float>::max();
    for (int cr = r0; cr < r1; cr += chunk_cells) {
        for (int cc = c0; cc < c1; cc += chunk_cells) {
            const int first = static_cast<int>(result.indices.size());
            Vec3 min{huge, huge, huge};
            Vec3 max{-huge, -huge, -huge};
            for (int row = cr; row < std::min(cr + chunk_cells, r1); ++row) {
                for (int col = cc; col < std::min(cc + chunk_cells, c1);
                     ++col) {
                    const float x0 = col * 256.0f;
                    const float x1 = (col + 1) * 256.0f;
                    const float zn = row * 256.0f - z_flip;
                    const float zs = (row + 1) * 256.0f - z_flip;
                    const Vec3 p_nw{x0, static_cast<float>(height(col, row)),
                                    zn};
                    const Vec3 p_ne{x1,
                                    static_cast<float>(height(col + 1, row)),
                                    zn};
                    const Vec3 p_se{
                        x1, static_cast<float>(height(col + 1, row + 1)), zs};
                    const Vec3 p_sw{x0,
                                    static_cast<float>(height(col, row + 1)),
                                    zs};
                    min = retroeng::min(
                        min, retroeng::min(retroeng::min(p_nw, p_ne),
                                           retroeng::min(p_se, p_sw)));
                    max = retroeng::max(
                        max, retroeng::max(retroeng::max(p_nw, p_ne),
                                           retroeng::max(p_se, p_sw)));

                    const int b2 = layer2(col, row);
                    const int tile = b2 & 0x3F;
                    const int orient =
                        ((b2 & 0x40) >> 6) | ((b2 & 0x80) >> 6);
                    retroeng::Vec2 q[4] = {{0.0f, 0.0f},
                                           {1.0f, 0.0f},
                                           {1.0f, 1.0f},
                                           {0.0f, 1.0f}};
                    for (int turn = 0; turn < orient; ++turn) {
                        for (retroeng::Vec2& corner : q) {
                            corner = retroeng::Vec2{1.0f - corner.y, corner.x};
                        }
                    }

                    const auto size = sizes[static_cast<std::size_t>(tile)];
                    const int w = size.first;
                    const int h = size.second;
                    const int ax = tile % atlas_columns * slot;
                    const int ay = tile / atlas_columns * slot;
                    const auto at =
                        static_cast<std::uint32_t>(result.vertices.size());
                    // Half a texel in from each edge: nearest sampling never
                    // reaches the next slot.
                    auto uv = [&](const retroeng::Vec2& local) {
                        return retroeng::Vec2{
                            (ax + 0.5f + local.x * (w - 1)) / side,
                            (ay + 0.5f + local.y * (h - 1)) / side};
                    };
                    result.vertices.emplace_back(p_nw, uv(q[0]), Vertex::white,
                                                 normal(col, row));
                    result.vertices.emplace_back(p_ne, uv(q[1]), Vertex::white,
                                                 normal(col + 1, row));
                    result.vertices.emplace_back(
                        p_se, uv(q[2]), Vertex::white,
                        normal(col + 1, row + 1));
                    result.vertices.emplace_back(
                        p_sw, uv(q[3]), Vertex::white,
                        normal(col, row + 1));
                    const std::uint32_t indices[6] = {at, at + 1, at + 2,
                                                      at, at + 2, at + 3};
                    result.indices.insert(result.indices.end(), indices,
                                          indices + 6);
                }
            }

            const int count = static_cast<int>(result.indices.size()) - first;
            if (count > 0) {
                result.chunks.push_back(TerrainChunk{first, count, min, max});
            }
        }
    }

    return result;
}

Terrain::Terrain(retroeng::render::Renderer& renderer,
                 const formats::WldTerrain& wld, TextureStore& textures,
                 TextureHandle palette, TerrainCells cells)
    : Terrain(renderer, textures, palette,
              build(wld, layout(textures.bank(tile_bank)), cells)) {}

Terrain::Terrain(retroeng::render::Renderer& renderer, TextureStore& textures,
                 TextureHandle palette, TerrainGeometry geometry) {
    const formats::TextureBank* bank = textures.bank(tile_bank);
    const int slot = layout(bank).slot;
    const int side = slot * atlas_columns;
    std::vector<std::uint8_t> atlas(
        static_cast<std::size_t>(side) * side,
        static_cast<std::uint8_t>(formats::HazeTable::haze_index));
    for (int t = 0; t < tiles; ++t) {
        const formats::TextureRecord* r =
            bank != nullptr && t < static_cast<int>(bank->records().size())
                ? &bank->records()[static_cast<std::size_t>(t)]
                : nullptr;
        if (r == nullptr || r->is_empty()) {
            continue;
        }

        const int ax = t % atlas_columns * slot;
        const int ay = t / atlas_columns * slot;
        for (int y = 0; y < r->height; ++y) {
            std::copy_n(r->pixels.begin() +
                            static_cast<std::ptrdiff_t>(y) * r->width,
                        r->width,
                        atlas.begin() +
                            static_cast<std::ptrdiff_t>((ay + y) * side + ax));
        }
    }

    TextureStore::opaque_zero(atlas);
    const TextureHandle texture =
        renderer.create_index_texture(side, side, atlas.data(), atlas.size());
    if (std::optional<HdAtlas> hd = hd_atlas(textures, bank, slot, side)) {
        // Released: the atlas is made here alone and drawn through the level's
        // palette only.
        renderer.replace_texture(
            texture, hd->side, hd->side, hd->rgba.data(), hd->rgba.size(),
            hd->relief ? hd->relief->data() : nullptr,
            hd->relief ? hd->relief->size() : 0,
            retroeng::render::HdPixels::Released);
    }

    textures.track_bank_surface(texture, tile_bank);

    material_ = ground_material(texture, palette);
    // The same draw every frame: kept in the lamps' still shadow maps.
    material_.caster = caster_of(LevelDraw::Ground);
    chunks_ = std::move(geometry.chunks);
    triangles_ = static_cast<int>(geometry.indices.size() / 3);
    mesh_ = renderer.create_mesh(geometry.vertices.data(),
                                 geometry.vertices.size(),
                                 geometry.indices.data(),
                                 geometry.indices.size());
}

int Terrain::draw(retroeng::render::Renderer& renderer, const Vec3& eye,
                  float far, const std::optional<Material>& material) {
    int drawn = 0;
    for (const TerrainChunk& chunk : chunks_) {
        if (retroeng::distance(chunk.centre(), eye) - chunk.radius() > far) {
            continue;
        }

        renderer.draw(mesh_, chunk.first, chunk.count,
                      material ? *material : material_, 0, Mat4::identity(),
                      Bounds{chunk.min, chunk.max});
        ++drawn;
    }
    return drawn;
}

Material Terrain::ground_material(retroeng::render::TextureHandle texture,
                                  retroeng::render::TextureHandle palette) {
    return Material{texture, palette, retroeng::Vec4::one(), 1,
                    retroeng::render::RenderState::double_sided(),
                    retroeng::render::Shading::Lit};
}

}  // namespace skynet
