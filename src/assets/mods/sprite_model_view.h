#pragma once

// Port of SkyNet.Game/Mods/SpriteModelView.cs: draws SpriteModels on one
// renderer: a static model as a prop's replacement mesh (ReplacementMesh), an
// animated one through the engine's AnimatedMesh with its first clip looping
// (one pose a frame, shared by every copy). Meshes are made on first draw, one
// per model read (a remount reads new ones).

#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "retroeng/render/animated_mesh.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "assets/model_mesh.h"
#include "assets/mods/lod_mesh.h"
#include "assets/mods/lod_settings.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::mods {

struct SpriteModel;
class KeptSurfaces;
class AnimatedLods;

class SpriteModelView {
public:
    /// `kept`: the surfaces kept across maps; null: made in the map's scope.
    SpriteModelView(retroeng::render::Renderer& renderer,
                    retroeng::render::TextureHandle palette,
                    KeptSurfaces* kept = nullptr);

    /// Queues `model` standing on `foot` (see SpriteModel::world()), at the
    /// level of detail `view` sees (none: the model itself).
    void draw(const SpriteModel& model, retroeng::Vec3 foot, float height,
              float seconds, int seed, const LodView& view = {});

    /// Queues `model` placed by `world` (a thrown item's
    /// SpriteModel::tumbled()).
    void draw(const SpriteModel& model, const retroeng::Mat4& world,
              float seconds, int seed);

    /// The materials of every model made so far, for Renderer::warm_up().
    std::vector<retroeng::render::Material> materials() const;

    /// The map's scope was released: the meshes made in it are made again on
    /// their next draw (SpriteModelView.Release).
    void release() { built_.clear(); }

private:
    // Queues `model` placed by `world`, its level of detail picked by `view`.
    void place(const SpriteModel& model, const retroeng::Mat4& world,
               float seconds, int seed, const LodView& view);

    struct Built {
        std::optional<LodMesh> mesh;
        std::unique_ptr<retroeng::render::AnimatedMesh> animated;
        std::unique_ptr<retroeng::AnimatedInstance> instance;
        /// The animated model's levels of detail (null: the model alone).
        const AnimatedLods* lods = nullptr;
        float posed_at = std::numeric_limits<float>::quiet_NaN();
    };

    /// The level a copy (by seed) draws (-1 the first time); a model without
    /// levels keeps none.
    int& level_of(int seed, int levels);

    Built& build(const SpriteModel& model);

    /// The shared instance at `seconds` on the first clip (once a frame).
    static void pose(Built& built, retroeng::AnimatedInstance& instance,
                     float seconds);

    retroeng::render::Renderer& renderer_;
    retroeng::render::TextureHandle palette_;
    KeptSurfaces* kept_ = nullptr;
    std::map<const SpriteModel*, Built> built_;
    /// The level each copy (by seed) draws, kept between frames (the
    /// hysteresis).
    std::map<int, int> levels_;
    int single_level_ = 0;
};

}  // namespace skynet::mods
