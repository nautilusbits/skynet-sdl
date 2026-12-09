#include "assets/mods/sprite_model_view.h"

#include <chrono>
#include <utility>

#include "retroeng/core/load_hitches.h"
#include "retroeng/render/renderer.h"
#include "assets/mods/animated_lods.h"
#include "assets/mods/model_replacement.h"
#include "assets/mods/replacement_mesh.h"
#include "assets/mods/sprite_models.h"

namespace skynet::mods {

namespace {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::Material;
using retroeng::render::Renderer;
using retroeng::render::TextureHandle;

}  // namespace

SpriteModelView::SpriteModelView(Renderer& renderer, TextureHandle palette,
                                 KeptSurfaces* kept)
    : renderer_(renderer), palette_(palette), kept_(kept) {}

void SpriteModelView::draw(const SpriteModel& model, Vec3 foot, float height,
                           float seconds, int seed, const LodView& view) {
    place(model, model.world(foot, height, seconds, seed), seconds, seed,
          view);
}

void SpriteModelView::draw(const SpriteModel& model, const Mat4& world,
                           float seconds, int seed) {
    place(model, world, seconds, seed, LodView{});
}

void SpriteModelView::place(const SpriteModel& model, const Mat4& world,
                            float seconds, int seed, const LodView& view) {
    Built& built = build(model);
    if (built.mesh) {
        int& level = level_of(seed, built.mesh->levels());
        level = built.mesh->pick(level, view, world);
        built.mesh->draw(renderer_, level, world);
        return;
    }

    if (!built.animated || !built.instance) {
        return;
    }

    pose(built, *built.instance, seconds);
    const std::optional<retroeng::render::Bounds> bounds =
        built.animated->posed(*built.instance);
    if (!bounds) {
        return;
    }

    if (built.lods == nullptr || built.lods->levels() <= 1) {
        built.animated->draw(renderer_, *built.instance, world, *bounds);
        return;
    }

    // The level this copy draws: its parts alone, each in its own material.
    int& at = level_of(seed, built.lods->levels());
    at = built.lods->pick(at, view, world, *bounds);
    for (const int part : built.lods->parts(at)) {
        built.animated->draw_part(renderer_, *built.instance, part, world,
                                  *bounds, built.animated->material_of(part));
    }
}

int& SpriteModelView::level_of(int seed, int levels) {
    if (levels <= 1) {
        single_level_ = 0;
        return single_level_;
    }

    return levels_.try_emplace(seed, -1).first->second;
}

std::vector<Material> SpriteModelView::materials() const {
    std::vector<Material> result;
    for (const auto& entry : built_) {
        const Built& built = entry.second;
        if (built.mesh) {
            for (const ModelMesh& mesh : built.mesh->all()) {
                for (const ModelMesh::Part& part : mesh.parts()) {
                    result.push_back(part.material);
                }
            }
        } else if (built.animated) {
            const int parts =
                static_cast<int>(built.animated->model().parts().size());
            for (int part = 0; part < parts; ++part) {
                result.push_back(built.animated->material_of(part));
            }
        }
    }
    return result;
}

SpriteModelView::Built& SpriteModelView::build(const SpriteModel& model) {
    const auto found = built_.find(&model);
    if (found != built_.end()) {
        return found->second;
    }

    const auto started = std::chrono::steady_clock::now();
    Built built;
    if (model.static_model) {
        built.mesh = LodMesh::build(renderer_, palette_, *model.static_model,
                                    Mat4::identity(), kept_);
    } else if (model.animated) {
        std::vector<Material> materials;
        materials.reserve(model.surfaces.size());
        for (const ReplacementSurface& surface : model.surfaces) {
            materials.push_back(ReplacementMesh::material(
                renderer_, palette_, surface, kept_));
        }
        // The merged model when the model has levels of detail (one instance
        // poses them all).
        const retroeng::AnimatedModel& drawn =
            model.lods ? model.lods->model() : *model.animated;
        built.lods = model.lods ? &*model.lods : nullptr;
        built.animated = std::make_unique<retroeng::render::AnimatedMesh>(
            renderer_, drawn, materials.data(), materials.size());
        built.instance = std::make_unique<retroeng::AnimatedInstance>(drawn);
        built.instance->play(drawn.clips()[0], retroeng::ClipLoop::Repeat);
    }

    Built& made = built_.emplace(&model, std::move(built)).first->second;
    retroeng::devtools::LoadHitches::since("sprite-model mesh", started);
    return made;
}

void SpriteModelView::pose(Built& built, retroeng::AnimatedInstance& instance,
                           float seconds) {
    if (seconds == built.posed_at) {
        return;
    }

    // The clock went back (a restart, a rewound demo): the clip from its start.
    if (seconds < instance.time()) {
        instance.play(instance.model().clips()[0],
                      retroeng::ClipLoop::Repeat);
    }

    instance.advance(seconds - instance.time());
    built.posed_at = seconds;
}

}  // namespace skynet::mods
