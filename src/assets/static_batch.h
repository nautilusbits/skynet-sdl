#pragma once

// Port of SkyNet.Game/StaticBatch.cs: placed model surfaces merged into one
// world-space mesh, one index range per surface key (texture or flat index):
// every prop, robot and segment of a level costs one draw per texture rather
// than one per model and texture. A vertex may carry a shade level (0-63, a row
// of the shade table) in its colour's alpha, for Material::vertex_shade. Vertex
// normals are turned by the placement, always (place_normal()).

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "retroeng/render/culling.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/vertex.h"
#include "assets/level_draw.h"
#include "assets/model_mesh.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::MeshChunk;
using retroeng::render::MeshHandle;
using retroeng::render::RenderState;
using retroeng::render::Shading;
using retroeng::render::Vertex;

class StaticBatch {
public:
    /// The placed surfaces of one key.
    struct Bucket {
        SurfaceKey key;
        std::optional<GpuTexture> texture;
        std::vector<Vertex> vertices;
        std::vector<std::uint32_t> indices;
    };

    /// One bucket to build from: its key and texture, and its vertices,
    /// indices and (a level's world mesh) spatial pieces.
    struct BuildBucket {
        SurfaceKey key;
        std::optional<GpuTexture> texture;
        const std::vector<Vertex>* vertices = nullptr;
        const std::vector<std::uint32_t>* indices = nullptr;
        const std::vector<MeshChunk>* pieces = nullptr;
    };

    /// A vertex's shade level (0-63) from its world position and normal.
    using ShadeFn = std::function<std::uint8_t(const Vec3& position,
                                               const Vec3& normal)>;

    int placed() const { return placed_; }

    /// Adds the surfaces placed by `world`; `shade` gives a vertex's shade level
    /// from its world position and normal (empty: the alpha stays 255).
    void add(const std::vector<ModelSurface>& surfaces, const Mat4& world,
             const ShadeFn& shade = {});

    /// One surface placed by `world`, appended to `vertices` and `indices`
    /// (indices rebased onto the vertices already there).
    static void place(const ModelSurface& surface, const Mat4& world,
                      const ShadeFn& shade, std::vector<Vertex>& vertices,
                      std::vector<std::uint32_t>& indices);

    /// The buckets so far in the order they were opened.
    const std::vector<Bucket>& buckets() const { return buckets_; }

    /// A packed vertex normal turned by a placement (rotation and translation,
    /// so its 3 x 3 part turns normals as it turns positions); none stays none.
    static std::uint32_t place_normal(std::uint32_t packed, const Mat4& world);

    /// Every vertex added so far, bucket by bucket (tests and tools).
    std::vector<Vertex> vertices() const;

    /// One mesh of every surface added, its parts in key order; nullopt when
    /// empty. `vertex_shade`: the materials shade by the vertex alpha (from row
    /// 0); `shading`: their enhanced look (lit unless said).
    std::optional<ModelMesh> build(retroeng::render::Renderer& renderer,
                                   TextureHandle palette,
                                   const RenderState& state,
                                   bool vertex_shade = false,
                                   Shading shading = Shading::Lit) const;

    /// One mesh of `buckets`, its parts in key order (the textures' handle
    /// index, then the flat index); nullopt when empty. `draw`: the level's
    /// draw it is, for its shadow casters (caster_of; nullopt: dynamic).
    static std::optional<ModelMesh> build(
        retroeng::render::Renderer& renderer, TextureHandle palette,
        const RenderState& state, const std::vector<BuildBucket>& buckets,
        bool vertex_shade = false, Shading shading = Shading::Lit,
        std::optional<LevelDraw> draw = std::nullopt);

private:
    std::vector<Bucket> buckets_;
    std::map<SurfaceKey, std::size_t> by_key_;
    int placed_ = 0;
};

}  // namespace skynet
