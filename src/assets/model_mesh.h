#pragma once

// Port of SkyNet.Game/ModelMesh.cs: a .3D model as one mesh, its faces grouped
// by texture word into index ranges, each with its material: an index texture
// from TEXTURE.<bank> or, for the "solid colour" words (<= 0xFF, banks 0/1), a
// flat palette index. Positions are Y-up world units, fans kept in stored order:
// counter-clockwise from the visible side, back faces culled, as DOS does. An
// animated record's part names its texture, whose frame the draw picks.
//
// Vertex normals (for the enhanced look; the original look ignores them):
// props, buildings and cockpits are faceted, each face its outward normal as
// DOS lit it; robots and bolts are smoothed across faces meeting within
// smooth_angle_deg. Sprites and billboards carry none (0): they turn to the
// camera every frame, so a lit billboard takes its normal in the shader.

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/culling.h"
#include "retroeng/render/draw_set.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/vertex.h"
#include "assets/texture_store.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class Model3D;
struct ModelFace;
}

namespace skynet {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Bounds;
using retroeng::render::Material;
using retroeng::render::MeshChunk;
using retroeng::render::MeshHandle;
using retroeng::render::RenderState;
using retroeng::render::Shading;
using retroeng::render::Vertex;

/// What a model surface is drawn with: an index texture, or (no texture) a flat
/// palette index.
struct SurfaceKey {
    TextureHandle texture;
    int flat_index = 0;

    bool operator==(const SurfaceKey& other) const {
        return texture == other.texture && flat_index == other.flat_index;
    }
    bool operator!=(const SurfaceKey& other) const { return !(*this == other); }

    /// An order for maps of buckets (build() sorts by texture index, then the
    /// flat index, as the C# does).
    bool operator<(const SurfaceKey& other) const {
        if (texture.index != other.texture.index) {
            return texture.index < other.texture.index;
        }
        if (texture.generation != other.texture.generation) {
            return texture.generation < other.texture.generation;
        }
        return flat_index < other.flat_index;
    }
};

/// One texture's faces of a .3D frame: local Y-up positions, texel coordinates
/// and the GPU normal (Vertex::normal, from ModelMesh::corner_normals), the
/// winding normal per vertex (normals: the indoor vertex shade and the emissive
/// lamps read it) and triangle indices into its own vertices.
struct ModelSurface {
    SurfaceKey key;
    std::optional<GpuTexture> texture;
    std::vector<Vertex> vertices;
    std::vector<Vec3> normals;
    std::vector<std::uint32_t> indices;
};

class ModelMesh {
public:
    /// One index range of the mesh and its material.
    /// `bounds`: the part's vertices' box (the mesh's space): a view that
    /// cannot see it skips the draw. `chunks`: the part's spatial pieces (a
    /// level's world mesh: one per map cell), culled one by one.
    struct Part {
        int first = 0;
        int count = 0;
        Material material;
        std::optional<GpuTexture> texture;
        std::optional<Bounds> bounds;
        std::vector<MeshChunk> chunks;
    };

    ModelMesh(MeshHandle mesh, std::vector<Part> parts, int triangles)
        : mesh_(mesh), parts_(std::move(parts)), triangles_(triangles) {}

    MeshHandle mesh() const { return mesh_; }
    const std::vector<Part>& parts() const { return parts_; }
    int triangles() const { return triangles_; }

    /// Queues a part placed by `world`, culled per view by its pieces or its
    /// box.
    void draw(retroeng::render::Renderer& renderer, const Part& part, int frame,
              const Mat4& world) const;
    /// The same, drawn with `material` in place of the part's.
    void draw(retroeng::render::Renderer& renderer, const Part& part,
              const Material& material, int frame, const Mat4& world) const;

    /// A part placed by `world` as a draw set's item, drawn as draw() draws
    /// it (its pieces, its box or the plain range).
    retroeng::render::Item item(const Part& part, int frame,
                                const Mat4& world) const;

    /// The smoothing-group angle of robot and bolt normals (the Godot port's
    /// ENHANCED SMOOTH_ANGLE_DEG): faces meeting at less than this share a
    /// normal.
    static constexpr float smooth_angle_deg = 55.0f;

    /// A frame's faces grouped by texture word (ascending), one surface each.
    /// `smooth`: smooth the vertex normals across soft edges (robots, bolts);
    /// otherwise faceted. `skin`: faces textured from bank `from` take the same
    /// record of bank `to` instead (a deathmatch avatar's skin: SKYNET.EXE's
    /// avatar table +0 names the bank).
    static std::vector<ModelSurface> surfaces(
        const formats::Model3D& model, TextureStore& textures, int frame = 0,
        bool smooth = false,
        std::optional<std::pair<int, int>> skin = std::nullopt);

    /// A face's outward normal: its stored normal when that agrees with the
    /// winding (the visible, counter-clockwise side; nearly every face),
    /// otherwise the winding's own (Newell's normal over the whole polygon).
    /// Zero only when the face is degenerate and stores nothing usable.
    static Vec3 outward_normal(const Vec3* positions, std::size_t count,
                               const std::optional<Vec3>& stored);

    /// Every face corner's normal: the face's outward_normal (faceted) when
    /// `smooth_angle_deg` <= 0; otherwise the mean of the outward normals of
    /// the faces sharing that corner's position whose normal lies within the
    /// angle of this face's (the Godot port's smooth_normals, each face counted
    /// once), so soft edges blend and hard edges stay hard.
    static std::vector<std::vector<Vec3>> corner_normals(
        const std::vector<std::vector<Vec3>>& faces,
        const std::vector<std::optional<Vec3>>& stored, float smooth_angle_deg);

    /// The material a surface key draws with; `shading` is its enhanced look
    /// (the original look ignores it).
    static Material material_for(const SurfaceKey& key,
                                 const std::optional<GpuTexture>& texture,
                                 TextureHandle palette, const RenderState& state,
                                 Shading shading = Shading::Lit);

    /// Frame 0 of a model as its own mesh; nullopt when it has no faces to
    /// draw.
    static std::optional<ModelMesh> build(retroeng::render::Renderer& renderer,
                                          const formats::Model3D& model,
                                          TextureStore& textures,
                                          TextureHandle palette);

    /// `smooth`: smoothed vertex normals (a bolt), else faceted. `shading`: the
    /// enhanced look's shading (the dusk dome: unlit).
    static std::optional<ModelMesh> build(
        retroeng::render::Renderer& renderer, const formats::Model3D& model,
        TextureStore& textures, TextureHandle palette, const RenderState& state,
        bool smooth = false, Shading shading = Shading::Lit);

private:
    MeshHandle mesh_;
    std::vector<Part> parts_;
    int triangles_ = 0;
};

}  // namespace skynet
