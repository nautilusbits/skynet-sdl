#include "assets/mods/replacement_mesh.h"

#include "assets/mods/kept_surfaces.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/gltf.h"
#include "retroeng/core/load_hitches.h"
#include "retroeng/render/renderer.h"
#include "formats/model3d.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/model_replacement.h"
#include "assets/static_batch.h"
#include "assets/texture_store.h"

namespace skynet::mods {

namespace {

using retroeng::GltfPrimitive;
using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Material;
using retroeng::render::Renderer;
using retroeng::render::RenderState;
using retroeng::render::TextureHandle;
using retroeng::render::Vertex;

/// The index texture standing for a colour texture: 4 x 4.
constexpr int index_side = 4;

/// The index texture standing for `surface`'s colours: kept across maps when
/// `kept` has one, else made in the current scope.
TextureHandle surface_texture(Renderer& renderer, KeptSurfaces* kept,
                              const ReplacementSurface& drawn,
                              ReplacementMesh::Made* made = nullptr) {
    if (kept != nullptr) {
        if (std::optional<TextureHandle> handle = kept->texture(drawn)) {
            return *handle;
        }
    }

    // Made in this scope already (an avatar's 41 frames share one atlas).
    const ReplacementSurface& surface = drawn.look();
    if (made != nullptr) {
        const auto shared = made->find(&surface);
        if (shared != made->end()) {
            return shared->second;
        }
    }

    const std::vector<std::uint8_t> opaque(
        static_cast<std::size_t>(index_side) * index_side, 1);
    const TextureHandle handle = renderer.create_index_texture(
        index_side, index_side, opaque.data(), opaque.size());
    renderer.replace_texture(handle, surface.colour.width,
                             surface.colour.height,
                             surface.colour.rgba.data(),
                             surface.colour.rgba.size());
    if (made != nullptr) {
        made->emplace(&surface, handle);
    }
    return handle;
}

}  // namespace

Material ReplacementMesh::material(Renderer& renderer, TextureHandle palette,
                                   const ReplacementSurface& surface,
                                   KeptSurfaces* kept) {
    const int layers =
        surface.maps ? Renderer::surface_map_layers : 1;
    const TextureHandle handle = surface_texture(renderer, kept, surface);
    const SurfaceKey key{handle, -1};
    GpuTexture texture;
    texture.handle = handle;
    texture.width = index_side;
    texture.height = index_side;
    texture.frames = layers;
    return surface.apply(ModelMesh::material_for(
        key, std::optional<GpuTexture>(texture),
        kept != nullptr ? kept->palette() : palette, RenderState::solid()));
}

std::optional<ModelMesh> ReplacementMesh::build(
    Renderer& renderer, TextureHandle palette,
    const ModelReplacement& replacement, const Mat4& placement,
    KeptSurfaces* kept, Made* made) {
    Mat4 inverse = Mat4::identity();
    if (!placement.try_invert(inverse)) {
        inverse = Mat4::identity();
    }
    const Mat4 turn_normal = inverse.transposed();
    const bool mirrored = placement.determinant() < 0.0f;

    struct BucketData {
        SurfaceKey key;
        GpuTexture texture;
        std::vector<Vertex> vertices;
        std::vector<std::uint32_t> indices;
        const ReplacementSurface* surface = nullptr;
    };

    std::vector<BucketData> data;
    for (std::size_t m = 0; m < replacement.surfaces.size(); ++m) {
        const ReplacementSurface& surface = replacement.surfaces[m];
        BucketData bucket;
        bucket.surface = &surface;

        for (const GltfPrimitive& primitive : replacement.model.primitives) {
            if (static_cast<std::size_t>(replacement.surface_of(primitive)) !=
                m) {
                continue;
            }

            const auto at = static_cast<std::uint32_t>(bucket.vertices.size());
            std::optional<std::vector<Vec4>> tangents;
            if (surface.maps && primitive.uvs) {
                if (primitive.tangents) {
                    tangents = *primitive.tangents;
                } else {
                    tangents = retroeng::TangentSpace::generate(
                        primitive.positions, primitive.normals, *primitive.uvs,
                        primitive.indices);
                }
            }

            for (std::size_t i = 0; i < primitive.positions.size(); ++i) {
                const Vec3 normal =
                    primitive.normals
                        ? turn_normal.transform_direction(
                              (*primitive.normals)[i])
                        : Vec3{0.0f, 0.0f, 0.0f};
                const std::uint32_t colour =
                    tangents ? ReplacementSurface::pack_tangent(
                                   (*tangents)[i], placement, mirrored)
                             : Vertex::white;
                bucket.vertices.push_back(Vertex{
                    retroeng::transform(primitive.positions[i], placement),
                    primitive.uvs ? (*primitive.uvs)[i] : Vec2{0.0f, 0.0f},
                    colour, Vertex::pack_normal(normal)});
            }

            for (std::size_t i = 0; i + 2 < primitive.indices.size();
                 i += 3) {
                const std::uint32_t a = primitive.indices[i];
                const std::uint32_t b = primitive.indices[i + 1];
                const std::uint32_t c = primitive.indices[i + 2];
                if (mirrored) {
                    bucket.indices.push_back(at + a);
                    bucket.indices.push_back(at + c);
                    bucket.indices.push_back(at + b);
                } else {
                    bucket.indices.push_back(at + a);
                    bucket.indices.push_back(at + b);
                    bucket.indices.push_back(at + c);
                }
            }
        }

        if (bucket.indices.empty()) {
            continue;
        }

        // The index texture stands for the colour texture: 4 x 4 (a row per
        // layer with maps).
        const int layers =
            surface.maps ? Renderer::surface_map_layers : 1;
        const TextureHandle handle =
            surface_texture(renderer, kept, surface, made);
        bucket.key = SurfaceKey{handle, -1};
        bucket.texture.handle = handle;
        bucket.texture.width = index_side;
        bucket.texture.height = index_side;
        bucket.texture.frames = layers;
        data.push_back(std::move(bucket));
    }

    std::vector<StaticBatch::BuildBucket> views;
    views.reserve(data.size());
    for (const BucketData& bucket : data) {
        StaticBatch::BuildBucket view;
        view.key = bucket.key;
        view.texture = bucket.texture;
        view.vertices = &bucket.vertices;
        view.indices = &bucket.indices;
        views.push_back(view);
    }

    std::optional<ModelMesh> mesh = StaticBatch::build(
        renderer, kept != nullptr ? kept->palette() : palette,
        RenderState::solid(), views);
    if (!mesh) {
        return std::nullopt;
    }

    std::map<int, const ReplacementSurface*> surfaces;
    for (const BucketData& bucket : data) {
        surfaces[static_cast<int>(bucket.key.texture.index)] = bucket.surface;
    }

    std::vector<ModelMesh::Part> parts = mesh->parts();
    for (ModelMesh::Part& part : parts) {
        const auto found =
            surfaces.find(static_cast<int>(part.material.texture.index));
        if (found != surfaces.end()) {
            part.material = found->second->apply(part.material);
        }
    }

    return ModelMesh(mesh->mesh(), std::move(parts), mesh->triangles());
}

ReplacedModels::ReplacedModels(Renderer& renderer, TextureHandle palette,
                               skynet::TextureStore& textures,
                               KeptSurfaces* kept)
    : renderer_(renderer),
      palette_(palette),
      textures_(textures),
      kept_(kept) {}

std::shared_ptr<const ModelMesh> ReplacedModels::mesh(
    const std::string& file, const skynet::formats::Model3D& dos, int frame) {
    if (!ModContent::has_models()) {
        return nullptr;
    }

    const std::size_t dot = file.find_last_of('.');
    const std::string name = dot == std::string::npos ? file : file.substr(0, dot);
    const std::shared_ptr<const ModelReplacement> main = ModContent::model(name);
    if (!main) {
        return nullptr;
    }
    const ModelReplacement* model = main->for_frame(frame);
    if (model == nullptr) {
        return nullptr;
    }

    const MeshKey mesh_key{file, model};
    const auto built = meshes_.find(mesh_key);
    if (built != meshes_.end()) {
        return built->second;
    }

    const PlacementKey placement_key{file, main.get()};
    const auto placed = placements_.find(placement_key);
    if (placed == placements_.end()) {
        // The DOS model's frame-0 box, from its faces as a prop's is measured.
        Vec3 min{std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max()};
        Vec3 max{std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest()};
        bool any = false;
        for (const ModelSurface& surface :
             ModelMesh::surfaces(dos, textures_)) {
            for (const Vertex& vertex : surface.vertices) {
                min = retroeng::min(min, vertex.position);
                max = retroeng::max(max, vertex.position);
                any = true;
            }
        }

        std::optional<Mat4> placement;
        if (any) {
            placement = main->sidecar.placement(main->model, {min, max});
        }
        placements_.emplace(placement_key, placement);
    }

    const auto started = std::chrono::steady_clock::now();
    const auto stored = placements_.find(placement_key);
    std::shared_ptr<const ModelMesh> built_mesh;
    if (stored->second) {
        if (std::optional<ModelMesh> built_model = ReplacementMesh::build(
                renderer_, palette_, *model, *stored->second, kept_,
                &made_)) {
            built_mesh =
                std::make_shared<const ModelMesh>(std::move(*built_model));
        }
    }
    meshes_.emplace(mesh_key, built_mesh);
    retroeng::devtools::LoadHitches::since("segment replacement mesh", started);
    return built_mesh;
}

std::vector<Material> ReplacedModels::materials() const {
    std::vector<Material> result;
    for (const auto& entry : meshes_) {
        if (!entry.second) {
            continue;
        }
        for (const ModelMesh::Part& part : entry.second->parts()) {
            result.push_back(part.material);
        }
    }
    return result;
}

void ReplacedModels::draw(const ModelMesh& mesh, const Mat4& world) {
    for (const ModelMesh::Part& part : mesh.parts()) {
        mesh.draw(renderer_, part, 0, world);
    }
}

}  // namespace skynet::mods
