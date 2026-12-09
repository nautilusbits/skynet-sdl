// Port of SkyNet.Game/Mods/LodMesh.cs: a replacement model's meshes, one per
// level of detail (see lod_mesh.h).

#include "assets/mods/lod_mesh.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "retroeng/render/renderer.h"
#include "assets/mods/model_replacement.h"
#include "assets/mods/replacement_mesh.h"

namespace skynet::mods {

std::optional<LodMesh> LodMesh::build(
    retroeng::render::Renderer& renderer,
    retroeng::render::TextureHandle palette,
    const ModelReplacement& replacement, const retroeng::Mat4& placement,
    KeptSurfaces* kept, ReplacementMesh::Made* made) {
    std::optional<ModelMesh> main = ReplacementMesh::build(
        renderer, palette, replacement, placement, kept, made);
    if (!main) {
        return std::nullopt;
    }

    LodMesh mesh;
    mesh.levels_.push_back(std::move(*main));
    for (const std::shared_ptr<ModelReplacement>& lod : replacement.lods) {
        if (!lod) {
            break;
        }
        std::optional<ModelMesh> level = ReplacementMesh::build(
            renderer, palette, *lod, placement, kept, made);
        if (!level) {
            break;
        }
        mesh.levels_.push_back(std::move(*level));
    }

    // The placed model's box: its centre and largest side size it on the
    // screen.
    retroeng::Vec3 min{std::numeric_limits<float>::max(),
                       std::numeric_limits<float>::max(),
                       std::numeric_limits<float>::max()};
    retroeng::Vec3 max{std::numeric_limits<float>::lowest(),
                       std::numeric_limits<float>::lowest(),
                       std::numeric_limits<float>::lowest()};
    bool any = false;
    for (const retroeng::GltfPrimitive& primitive :
         replacement.model.primitives) {
        for (const retroeng::Vec3& position : primitive.positions) {
            const retroeng::Vec3 placed =
                retroeng::transform(position, placement);
            min = retroeng::min(min, placed);
            max = retroeng::max(max, placed);
            any = true;
        }
    }

    mesh.settings_ = replacement.sidecar.lod;
    if (any) {
        const retroeng::Vec3 size = max - min;
        mesh.centre_ = (min + max) * 0.5f;
        mesh.size_ = std::max(size.x, std::max(size.y, size.z));
    }

    return mesh;
}

const ModelMesh& LodMesh::level(int level_index) const {
    const int clamped = std::clamp(level_index, 0,
                                   static_cast<int>(levels_.size()) - 1);
    return levels_[static_cast<std::size_t>(clamped)];
}

int LodMesh::pick(int current, const LodView& view,
                  const retroeng::Mat4& world) const {
    if (levels_.size() == 1) {
        return 0;
    }

    // The world's scale along its first axis (props: 1; sprite models: sized to
    // the sprite).
    const retroeng::Vec3 axis{world(0, 0), world(0, 1), world(0, 2)};
    const float scale = axis.length();
    const float fraction =
        view.fraction(retroeng::transform(centre_, world), size_ * scale);
    return std::min(settings_.pick(current, fraction),
                    static_cast<int>(levels_.size()) - 1);
}

void LodMesh::draw(retroeng::render::Renderer& renderer, int level_index,
                   const retroeng::Mat4& world) const {
    const ModelMesh& mesh = level(level_index);
    for (const ModelMesh::Part& part : mesh.parts()) {
        mesh.draw(renderer, part, 0, world);
    }
}

}  // namespace skynet::mods
