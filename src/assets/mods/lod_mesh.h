#pragma once

// Port of SkyNet.Game/Mods/LodMesh.cs: a replacement model's GPU meshes, one
// per level of detail (level 0: the model itself), all placed alike in the DOS
// model's space. Each level is its own mesh, so the engine still merges the
// draws of one level into instanced draws.

#include <map>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "assets/model_mesh.h"
#include "assets/mods/lod_settings.h"

namespace retroeng::render {
class Renderer;
}  // namespace retroeng::render

namespace skynet::mods {

class KeptSurfaces;
struct ModelReplacement;
struct ReplacementSurface;

class LodMesh {
public:
    /// `replacement` and its levels placed by `placement`; nullopt: the model
    /// itself has no mesh. A level without one is left out (with the levels
    /// after it). `made`: see ReplacementMesh::build.
    static std::optional<LodMesh> build(
        retroeng::render::Renderer& renderer,
        retroeng::render::TextureHandle palette,
        const ModelReplacement& replacement, const retroeng::Mat4& placement,
        KeptSurfaces* kept = nullptr,
        std::map<const ReplacementSurface*, retroeng::render::TextureHandle>*
            made = nullptr);

    /// Level 0, the model itself.
    const ModelMesh& main() const { return levels_.front(); }

    int levels() const { return static_cast<int>(levels_.size()); }

    /// Level `level`'s mesh (clamped to the coarsest).
    const ModelMesh& level(int level) const;

    /// The level to draw placed by `world` seen by `view`, now drawing
    /// `current` (-1: none yet).
    int pick(int current, const LodView& view, const retroeng::Mat4& world) const;

    /// Queues level `level` placed by `world`.
    void draw(retroeng::render::Renderer& renderer, int level,
              const retroeng::Mat4& world) const;

    /// Every level's mesh (materials to warm up).
    const std::vector<ModelMesh>& all() const { return levels_; }

private:
    std::vector<ModelMesh> levels_;
    LodSettings settings_;
    /// The placed model's box centre and largest side, which size it on the
    /// screen.
    retroeng::Vec3 centre_;
    float size_ = 0.0f;
};

}  // namespace skynet::mods
