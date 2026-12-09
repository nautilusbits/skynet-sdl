#include "editor/viewer_studio.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "retroeng/render/lights.h"
#include "render/enhanced/effect_preview.h"
#include "render/enhanced/effect_table.h"
#include "world/lights/emissive_lamps.h"
#include "render/enhanced/game_lights.h"

namespace skynet::editor {
namespace {

using retroeng::Vec3;

// The key light's way (from the upper left, on the camera's side: the camera
// starts at -Z) and colour (linear).
const Vec3& key_direction() {
    static const Vec3 way = retroeng::normalize(Vec3{0.5f, -1.0f, 0.7f});
    return way;
}

const Vec3& key() {
    static const Vec3 colour{1.05f, 1.0f, 0.95f};
    return colour;
}

// The soft fill: light from above, less from below.
const Vec3& sky() {
    static const Vec3 colour{0.34f, 0.35f, 0.38f};
    return colour;
}

const Vec3& ground() {
    static const Vec3 colour{0.16f, 0.16f, 0.17f};
    return colour;
}

}  // namespace

const Vec3& ViewerStudio::subject() {
    static const Vec3 origin{0.0f, 0.0f, 0.0f};
    return origin;
}

retroeng::render::TargetScene ViewerStudio::scene(
    const std::optional<retroeng::render::Lighting>& frame, float reach,
    std::vector<retroeng::render::PointLight> lights) {
    using retroeng::render::Lighting;
    using retroeng::render::TargetScene;

    if (!frame) {
        return TargetScene{};
    }

    Lighting studio{key_direction(), key(), sky(), ground(),
                    frame->shadow_quality,
                    std::min(frame->shadow_distance, reach), frame->glow,
                    retroeng::Vec4{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f};
    studio.up = Vec3::unit_y();
    studio.shadow_reach = reach;
    studio.shadow_filter = frame->shadow_filter;
    studio.occlusion_radius = frame->occlusion_radius;
    studio.occlusion_strength = frame->occlusion_strength;
    studio.glow_threshold = frame->glow_threshold;
    studio.glow_intensity = frame->glow_intensity;
    studio.surface_relief = frame->surface_relief;
    studio.relief_strength = frame->relief_strength;
    studio.relief_fill = frame->relief_fill;

    TargetScene result;
    result.lighting = studio;
    result.lights = std::move(lights);
    return result;
}

std::vector<retroeng::render::PointLight> ViewerStudio::effect_lights(
    std::string_view effect, float scale, float age) {
    using enhanced::EffectPreview;
    using enhanced::EffectTable;
    using lights::EmissiveLamps;
    using enhanced::GameLights;
    using retroeng::render::PointLight;

    if (effect == EffectTable::fire || effect == EffectTable::embers) {
        const float intensity =
            std::clamp(scale / EmissiveLamps::fire_height_div,
                       EmissiveLamps::fire_intensity_min,
                       EmissiveLamps::fire_intensity_max);
        const float range =
            std::clamp(scale * EmissiveLamps::fire_range_scale,
                       EmissiveLamps::fire_range_min,
                       EmissiveLamps::fire_range_max);
        return {PointLight{
            subject() + Vec3::unit_y() * (scale * EmissiveLamps::fire_light_height),
            EmissiveLamps::fire_colour(), range,
            retroeng::render::light_falloff::energy_at_ref(intensity)}};
    }

    if (effect != EffectTable::explosion &&
        effect != EffectTable::explosion_dust &&
        effect != EffectTable::explosion_debris &&
        effect != EffectTable::explosion_smoke) {
        return {};
    }

    // Fading over the preview's run (the game's steps down its frames).
    const float fade = std::max(0.0f, 1.0f - age / EffectPreview::duration(effect));
    return {PointLight{
        subject() + Vec3::unit_y() * (scale * 0.5f), GameLights::explosion(),
        std::max(scale * GameLights::explosion_range_scale,
                 GameLights::explosion_range_min),
        retroeng::render::light_falloff::energy_at_ref(GameLights::explosion_intensity *
                                        fade)}};
}

}  // namespace skynet::editor
