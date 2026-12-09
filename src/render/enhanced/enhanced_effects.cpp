#include "render/enhanced/enhanced_effects.h"

#include <algorithm>
#include <string>

#include "retroeng/core/log.h"
#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "world/behaviour/level_behaviour.h"
#include "render/enhanced/cloud_drift.h"
#include "render/enhanced/game_lights.h"
#include "render/level.h"
#include "render/weapons/weapon_renderer.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::render::PointLight;
using retroeng::render::Renderer;

EnhancedEffects::EnhancedEffects() = default;

EnhancedEffects::~EnhancedEffects() = default;

void EnhancedEffects::apply(Level& level, int light_budget,
                            ParticleLevel particles,
                            weapons::WeaponRenderer* weapons, bool effects) {
    level.light_budget = light_budget;
    level.particles = effects ? particles : ParticleLevel::Off;
    level.flames = effects;
    if (weapons != nullptr) {
        weapons->particles = particles;
        weapons->fire_mask = level.fire_mask_palette();
    }
}

void EnhancedEffects::gather(Renderer& renderer, Level* level,
                             const formats::GameData& data, const Vec3& eye,
                             float seconds,
                             behaviour::LevelBehaviour* behaviour,
                             weapons::WeaponSystem* weapons, bool lamp_posts) {
    if (!renderer.lighting().has_value() || level == nullptr) {
        renderer.set_lights(nullptr, 0);
        return;
    }

    gather_.begin();
    collect(gather_.all(), *level, data, seconds, eye,
            renderer.lighting()->shadow_quality, PlayKind::Campaign, behaviour,
            weapons, lamp_posts);
    const std::vector<PointLight>& frame_lights =
        gather_.finish(eye, level->far(), level->light_budget);
    renderer.set_lights(frame_lights.data(), frame_lights.size());
    CloudDrift::apply(renderer);
}

void EnhancedEffects::apply(
    Renderer& renderer, const std::vector<PointLight>& lights,
    const Vec3& eye, float reach, int budget) {
    gather_.begin();
    gather_.all().insert(gather_.all().end(), lights.begin(), lights.end());
    const std::vector<PointLight>& frame_lights =
        gather_.finish(eye, reach, budget);
    renderer.set_lights(frame_lights.data(), frame_lights.size());
}

void EnhancedEffects::collect(std::vector<PointLight>& into, Level& level,
                              const formats::GameData& data, float seconds,
                              const Vec3& eye,
                              retroeng::render::ShadowQuality shadows,
                              PlayKind play,
                              behaviour::LevelBehaviour* behaviour,
                              weapons::WeaponSystem* weapons,
                              bool lamp_posts) {
    const LevelKey shown{&level, level.load_id()};
    if (!lights_ || !same_level(lights_of_, shown) ||
        lights_with_posts_ != lamp_posts) {
        // The lamps are baked in the level's block (EmissiveLamps::for_map at
        // bake time).
        const std::vector<lights::MapLight> map =
            lamp_posts
                ? lights::LevelLights::map_lights_of(level.map(), &data,
                                             level.number())
                : lights::LevelLights::map_lights_of(level.map());
        lights_ = std::make_unique<lights::LevelLights>(map, level.block().lamps,
                                                level.number());
        lights_of_ = shown;
        lights_with_posts_ = lamp_posts;
        int steady = 0;
        int fires = 0;
        for (const lights::LampLight& lamp : lights_->lamps()) {
            (lamp.flicker ? fires : steady)++;
        }
        retroeng::Log::info(
            "Render",
            "Lights on MAP." + std::to_string(level.number()) + ": " +
                std::to_string(lights_->map_lights().size()) + " map, " +
                std::to_string(steady) + " art, " + std::to_string(fires) +
                " fire, " + std::to_string(lights_->spot_count()) + " spot");
    }

    if (behaviour != nullptr && states_of_ != behaviour) {
        states_ = std::make_unique<lights::BehaviourLights>(*behaviour);
        states_of_ = behaviour;
    }

    const int first = static_cast<int>(into.size());
    lights_->append(into, seconds, behaviour != nullptr ? states_.get()
                                                       : nullptr);
    const int lamps = static_cast<int>(into.size()) - first;
    if (weapons != nullptr) {
        GameLights::append(into, *weapons, nullptr, shadows, play);
    }

    const LampShadows::Site site = level.outdoor()
                                       ? LampShadows::Site::Outdoor
                                       : LampShadows::Site::Interior;
    lamp_shadows_.mark(into, first, lamps, eye, seconds, shadows, site);
}

bool EnhancedEffects::same_level(const LevelKey& built,
                                 const LevelKey& shown) {
    // The address alone is not enough: a level freed and the next loaded may
    // share it (release_level, then Level::load).
    return built.at == shown.at && built.load == shown.load;
}

void EnhancedEffects::forget() {
    lights_.reset();
    lights_of_ = {};
    states_.reset();
    states_of_ = nullptr;
}

}  // namespace skynet::enhanced
