#include "assets/static_batch.h"

#include <algorithm>
#include <numeric>
#include <utility>

#include "retroeng/render/renderer.h"

namespace skynet {

void StaticBatch::add(const std::vector<ModelSurface>& surfaces,
                      const Mat4& world, const ShadeFn& shade) {
    for (const ModelSurface& surface : surfaces) {
        auto found = by_key_.find(surface.key);
        if (found == by_key_.end()) {
            by_key_[surface.key] = buckets_.size();
            buckets_.push_back(Bucket{surface.key, surface.texture, {}, {}});
            found = by_key_.find(surface.key);
        }

        Bucket& bucket = buckets_[found->second];
        place(surface, world, shade, bucket.vertices, bucket.indices);
    }

    ++placed_;
}

void StaticBatch::place(const ModelSurface& surface, const Mat4& world,
                        const ShadeFn& shade, std::vector<Vertex>& vertices,
                        std::vector<std::uint32_t>& indices) {
    const auto at = static_cast<std::uint32_t>(vertices.size());
    for (std::size_t i = 0; i < surface.vertices.size(); ++i) {
        const Vertex& v = surface.vertices[i];
        const Vec3 p = world.transform_point(v.position);
        std::uint32_t colour = Vertex::white;
        if (shade) {
            Vec3 n = world.transform_direction(surface.normals[i]);
            if (n != Vec3{}) {
                n = n.normalized();
            }
            colour = Vertex::rgba(255, 255, 255, shade(p, n));
        }

        vertices.emplace_back(p, v.uv, colour, place_normal(v.normal, world));
    }

    for (std::uint32_t index : surface.indices) {
        indices.push_back(at + index);
    }
}

std::uint32_t StaticBatch::place_normal(std::uint32_t packed,
                                        const Mat4& world) {
    if (packed == 0) {
        return 0;
    }

    return Vertex::pack_normal(
        world.transform_direction(Vertex::unpack_normal(packed)));
}

std::vector<Vertex> StaticBatch::vertices() const {
    std::vector<Vertex> all;
    for (const Bucket& bucket : buckets_) {
        all.insert(all.end(), bucket.vertices.begin(), bucket.vertices.end());
    }
    return all;
}

std::optional<ModelMesh> StaticBatch::build(
    retroeng::render::Renderer& renderer, TextureHandle palette,
    const RenderState& state, bool vertex_shade, Shading shading) const {
    std::vector<BuildBucket> views;
    views.reserve(buckets_.size());
    for (const Bucket& bucket : buckets_) {
        views.push_back(BuildBucket{bucket.key, bucket.texture, &bucket.vertices,
                                    &bucket.indices, nullptr});
    }
    return build(renderer, palette, state, views, vertex_shade, shading);
}

std::optional<ModelMesh> StaticBatch::build(
    retroeng::render::Renderer& renderer, TextureHandle palette,
    const RenderState& state, const std::vector<BuildBucket>& buckets,
    bool vertex_shade, Shading shading, std::optional<LevelDraw> draw) {
    // The textures' handle index, then the flat index, as the C# sorts.
    std::vector<std::size_t> order(buckets.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&buckets](std::size_t a, std::size_t b) {
                         const SurfaceKey& ka = buckets[a].key;
                         const SurfaceKey& kb = buckets[b].key;
                         if (ka.texture.index != kb.texture.index) {
                             return ka.texture.index < kb.texture.index;
                         }
                         return ka.flat_index < kb.flat_index;
                     });

    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<ModelMesh::Part> parts;
    for (std::size_t at_bucket : order) {
        const BuildBucket& bucket = buckets[at_bucket];
        const int first = static_cast<int>(indices.size());
        const auto at = static_cast<std::uint32_t>(vertices.size());
        vertices.insert(vertices.end(), bucket.vertices->begin(),
                        bucket.vertices->end());
        for (std::uint32_t index : *bucket.indices) {
            indices.push_back(at + index);
        }

        Material material = ModelMesh::material_for(
            bucket.key, bucket.texture, palette, state, shading);
        if (vertex_shade) {
            material.shade = 0;
            material.vertex_shade = true;
        }

        if (draw) {
            material.caster = caster_of(
                *draw, bucket.texture ? bucket.texture->frames : 1);
        }

        std::vector<MeshChunk> chunks;
        if (bucket.pieces != nullptr && !bucket.pieces->empty()) {
            chunks = *bucket.pieces;
            for (MeshChunk& piece : chunks) {
                piece.first += first;
            }
        }

        std::vector<Vec3> points;
        points.reserve(bucket.indices->size());
        for (std::uint32_t index : *bucket.indices) {
            points.push_back((*bucket.vertices)[index].position);
        }

        const std::optional<retroeng::render::Bounds> box =
            retroeng::render::Bounds::of(points.data(), points.size());
        parts.push_back(ModelMesh::Part{
            first, static_cast<int>(indices.size()) - first, material,
            bucket.texture, box, std::move(chunks)});
    }

    if (indices.empty()) {
        return std::nullopt;
    }

    return ModelMesh{renderer.create_mesh(vertices.data(), vertices.size(),
                                          indices.data(), indices.size()),
                     std::move(parts),
                     static_cast<int>(indices.size() / 3)};
}

}  // namespace skynet
