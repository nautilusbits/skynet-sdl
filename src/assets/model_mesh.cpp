#include "assets/model_mesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "retroeng/render/renderer.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "assets/static_batch.h"

namespace skynet {

namespace {

Vec3 to_vec3(const formats::Vec3f& v) { return Vec3{v.x, v.y, v.z}; }

/// The rounding MathF.Round does (to even) for the welding key. Corners closer
/// than 1/4 unit share a position when smoothing (the Godot port's key).
int round_key(float value) {
    return static_cast<int>(std::nearbyint(value * 4.0f));
}

/// A face's corners from its lowest index on, winding kept: {5, 2, 9} and
/// {2, 9, 5} match, the back side {9, 2, 5} does not.
std::vector<int> corner_cycle(const std::vector<int>& indices) {
    std::vector<int> cycle = indices;
    std::rotate(cycle.begin(), std::min_element(cycle.begin(), cycle.end()),
                cycle.end());
    return cycle;
}

/// Faces repeating an earlier face's corners and side (BLG2.3D's face 7, a
/// flat copy of face 0, #96). DOS fills whole polygons, so one copy always
/// covers the other; a depth buffer splits them into triangles that fight.
/// The first in file order stays.
std::vector<bool> repeated_faces(const formats::Model3D& model) {
    std::vector<bool> repeated(model.faces().size(), false);
    std::set<std::vector<int>> seen;
    for (std::size_t i = 0; i < model.faces().size(); ++i) {
        repeated[i] = !seen.insert(corner_cycle(model.faces()[i].indices)).second;
    }
    return repeated;
}

}  // namespace

void ModelMesh::draw(retroeng::render::Renderer& renderer, const Part& part,
                     int frame, const Mat4& world) const {
    draw(renderer, part, part.material, frame, world);
}

void ModelMesh::draw(retroeng::render::Renderer& renderer, const Part& part,
                     const Material& material, int frame,
                     const Mat4& world) const {
    if (!part.chunks.empty()) {
        renderer.draw(mesh_, part.chunks.data(), part.chunks.size(), material,
                      frame, world);
    } else if (part.bounds) {
        renderer.draw(mesh_, part.first, part.count, material, frame, world,
                      *part.bounds);
    } else {
        renderer.draw(mesh_, part.first, part.count, material, frame, world);
    }
}

retroeng::render::Item ModelMesh::item(const Part& part, int frame,
                                       const Mat4& world) const {
    retroeng::render::Item item;
    item.mesh = mesh_;
    retroeng::render::Lod& level = item.lods[0];
    if (!part.chunks.empty()) {
        level.chunks = part.chunks.data();
        level.chunk_count = part.chunks.size();
    } else {
        level.first = part.first;
        level.count = part.count;
        level.bounds = part.bounds;
    }
    item.material = part.material;
    item.frame = frame;
    item.world = world;
    return item;
}

std::vector<ModelSurface> ModelMesh::surfaces(
    const formats::Model3D& model, TextureStore& textures, int frame,
    bool smooth, std::optional<std::pair<int, int>> skin) {
    const std::vector<formats::ModelVertex>& verts =
        frame > 0 && static_cast<std::size_t>(frame) < model.frames().size()
            ? model.frames()[static_cast<std::size_t>(frame)]
            : model.vertices();

    std::vector<std::vector<Vec3>> positions;
    std::vector<std::optional<Vec3>> stored;
    positions.reserve(model.faces().size());
    stored.reserve(model.faces().size());
    for (const formats::ModelFace& face : model.faces()) {
        std::vector<Vec3> corners;
        corners.reserve(face.indices.size());
        for (int index : face.indices) {
            corners.push_back(to_vec3(
                formats::Model3D::to_y_up(verts[static_cast<std::size_t>(index)])));
        }
        positions.push_back(std::move(corners));
        stored.push_back(face.stored_normal
                             ? std::optional<Vec3>(to_vec3(formats::Model3D::to_y_up(
                                   *face.stored_normal)))
                             : std::nullopt);
    }

    const std::vector<std::vector<Vec3>> corners =
        corner_normals(positions, stored, smooth ? smooth_angle_deg : 0.0f);

    // Faces by texture word, ascending; the faces of a group in file order.
    const std::vector<bool> repeated = repeated_faces(model);
    std::map<int, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < model.faces().size(); ++i) {
        if (repeated[i]) {
            continue;
        }
        groups[model.faces()[i].texture].push_back(i);
    }

    std::vector<ModelSurface> surfaces;
    for (const auto& group : groups) {
        const int word = group.first;
        int bank = word >> 7;
        const int record = word & 0x7F;
        if (skin && bank == skin->first && word > 0xFF) {
            bank = skin->second;
        }

        std::optional<GpuTexture> texture;
        SurfaceKey key;
        if (word <= 0xFF) {
            // Banks 0/1: a 1 x 1 record holding the palette index.
            const formats::TextureRecord* flat = textures.record(bank, record);
            key = SurfaceKey{
                TextureHandle{},
                flat != nullptr ? static_cast<int>(flat->pixels[0])
                                : formats::HazeTable::haze_index};
        } else {
            texture = textures.get(bank, record, true);
            key = texture
                      ? SurfaceKey{texture->handle, -1}
                      : SurfaceKey{TextureHandle{},
                                   formats::HazeTable::haze_index};
        }

        std::vector<Vertex> vertices;
        std::vector<Vec3> normals;
        std::vector<std::uint32_t> indices;
        for (std::size_t face_index : group.second) {
            const formats::ModelFace& face = model.faces()[face_index];
            const int texture_width = texture ? texture->width : 64;
            const int texture_height = texture ? texture->height : 64;
            const std::vector<formats::Vec2f> uvs = model.face_uvs(
                face, texture_width, texture_height, frame);
            const Vec3 normal = to_vec3(model.face_normal(face, frame));
            const std::vector<Vec3>& gpu = corners[face_index];
            const auto at = static_cast<std::uint32_t>(vertices.size());
            for (int k = 0; k < face.vertex_count(); ++k) {
                const std::size_t vertex_index =
                    static_cast<std::size_t>(face.indices[static_cast<std::size_t>(k)]);
                vertices.emplace_back(
                    to_vec3(formats::Model3D::to_y_up(verts[vertex_index])),
                    Vec2{uvs[static_cast<std::size_t>(k)].x,
                         uvs[static_cast<std::size_t>(k)].y},
                    Vertex::white,
                    Vertex::pack_normal(gpu[static_cast<std::size_t>(k)]));
                normals.push_back(normal);
            }

            for (const std::array<int, 3>& triangle :
                 formats::Model3D::triangle_fan(face)) {
                indices.push_back(at + static_cast<std::uint32_t>(triangle[0]));
                indices.push_back(at + static_cast<std::uint32_t>(triangle[1]));
                indices.push_back(at + static_cast<std::uint32_t>(triangle[2]));
            }
        }

        if (!indices.empty()) {
            surfaces.push_back(ModelSurface{key, texture, std::move(vertices),
                                            std::move(normals),
                                            std::move(indices)});
        }
    }

    return surfaces;
}

Vec3 ModelMesh::outward_normal(const Vec3* positions, std::size_t count,
                               const std::optional<Vec3>& stored) {
    Vec3 geometric{};
    for (std::size_t k = 0; k < count; ++k) {
        const Vec3& a = positions[k];
        const Vec3& b = positions[(k + 1) % count];
        geometric += Vec3{(a.y - b.y) * (a.z + b.z),
                          (a.z - b.z) * (a.x + b.x),
                          (a.x - b.x) * (a.y + b.y)};
    }

    geometric = geometric.length_squared() > 0.0f ? geometric.normalized()
                                                  : Vec3{};
    if (stored) {
        const float squared = stored->length_squared();
        if (squared > 0.0f && squared < std::numeric_limits<float>::infinity()) {
            const Vec3 s = stored->normalized();
            if (geometric == Vec3{} || dot(s, geometric) > 0.0f) {
                return s;
            }
        }
    }

    return geometric;
}

std::vector<std::vector<Vec3>> ModelMesh::corner_normals(
    const std::vector<std::vector<Vec3>>& faces,
    const std::vector<std::optional<Vec3>>& stored, float smooth_angle_deg_) {
    const std::size_t count = faces.size();
    std::vector<Vec3> face_normals(count);
    for (std::size_t f = 0; f < count; ++f) {
        face_normals[f] = outward_normal(
            faces[f].data(), faces[f].size(),
            f < stored.size() ? stored[f] : std::nullopt);
    }

    std::vector<std::vector<Vec3>> result(count);
    if (smooth_angle_deg_ <= 0.0f) {
        for (std::size_t f = 0; f < count; ++f) {
            result[f].assign(faces[f].size(), face_normals[f]);
        }
        return result;
    }

    auto key_of = [](const Vec3& p) {
        return std::array<int, 3>{round_key(p.x), round_key(p.y), round_key(p.z)};
    };

    std::map<std::array<int, 3>, std::vector<int>> by_corner;
    for (std::size_t f = 0; f < count; ++f) {
        for (const Vec3& p : faces[f]) {
            std::vector<int>& list = by_corner[key_of(p)];
            if (list.empty() ||
                list.back() != static_cast<int>(f)) {
                list.push_back(static_cast<int>(f));
            }
        }
    }

    const float cos_limit = std::cos(smooth_angle_deg_ * 3.14159265358979323846f /
                                     180.0f);
    for (std::size_t f = 0; f < count; ++f) {
        const Vec3& n = face_normals[f];
        result[f].resize(faces[f].size());
        for (std::size_t k = 0; k < faces[f].size(); ++k) {
            Vec3 sum{};
            for (int g : by_corner[key_of(faces[f][k])]) {
                if (dot(n, face_normals[static_cast<std::size_t>(g)]) >=
                    cos_limit) {
                    sum += face_normals[static_cast<std::size_t>(g)];
                }
            }

            result[f][k] = sum.length_squared() > 1e-12f ? sum.normalized() : n;
        }
    }

    return result;
}

Material ModelMesh::material_for(const SurfaceKey& key,
                                 const std::optional<GpuTexture>& texture,
                                 TextureHandle palette, const RenderState& state,
                                 Shading shading_) {
    Material material =
        key.texture.is_none()
            ? Material::flat_index(key.flat_index, palette, state)
            : Material{key.texture, palette, retroeng::Vec4::one(),
                       texture ? texture->frames : 1, state, shading_};
    material.shading = shading_;
    return material;
}

std::optional<ModelMesh> ModelMesh::build(
    retroeng::render::Renderer& renderer, const formats::Model3D& model,
    TextureStore& textures, TextureHandle palette) {
    return build(renderer, model, textures, palette, RenderState::solid());
}

std::optional<ModelMesh> ModelMesh::build(
    retroeng::render::Renderer& renderer, const formats::Model3D& model,
    TextureStore& textures, TextureHandle palette, const RenderState& state,
    bool smooth, Shading shading_) {
    StaticBatch batch;
    batch.add(surfaces(model, textures, 0, smooth), Mat4::identity());
    return batch.build(renderer, palette, state, false, shading_);
}

}  // namespace skynet
