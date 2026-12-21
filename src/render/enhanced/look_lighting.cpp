#include "render/enhanced/look_lighting.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "retroeng/render/half_float.h"
#include "retroeng/render/srgb.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "render/enhanced/lamp_shadows.h"
#include "render/enhanced/look_grade.h"
#include "render/enhanced/starry_sky.h"
#include "render/enhanced/sunset_sky.h"
#include "render/level.h"
#include "settings/menu_settings.h"
#include "world/dusk_maps.h"

namespace skynet::enhanced {

using retroeng::Vec2;
using retroeng::platform::Os;
using retroeng::render::AutoExposure;
using retroeng::render::IrradianceVolume;
namespace half_float = retroeng::render::half_float;
using retroeng::render::Lighting;
using retroeng::render::Reflections;
using retroeng::render::ShadowQuality;
using retroeng::render::VolumetricLight;
using retroeng::render::VolumetricQuality;
using retroeng::render::StarField;
using formats::Model3D;
using formats::ModelFace;
using formats::Palette;
using formats::TextureRecord;
using formats::Vec2f;
using formats::Vec3f;

namespace {

/// The fraction of the dome's samples taken as its brightest (the sun's glow).
constexpr float bright_fraction = 0.01f;
/// Samples per triangle edge on the dome.
constexpr int sample_steps = 6;

Vec3 to_vec3(const Vec3f& v) { return Vec3{v.x, v.y, v.z}; }

int wrap(int value, int size) { return ((value % size) + size) % size; }

/// The auto exposure's gain range, the same for every preset.
constexpr float exposure_min = 0.25f;
constexpr float exposure_max = 1.25f;

/// IrradianceVolume::to_bytes: the header's bytes ("REIV", version,
/// reserved, origin, spacing, sizes), then a colour's 4 half floats each.
constexpr std::size_t volume_header = 36;
constexpr std::size_t coefficients_a_colour = 4;

AutoExposure exposure_at(float key) {
    AutoExposure exposure;
    exposure.key = key;
    exposure.min = exposure_min;
    exposure.max = exposure_max;
    return exposure;
}

}  // namespace

const Vec3& LookLighting::outdoor_ambient() {
    static const Vec3 value{0.55f, 0.55f, 0.65f};
    return value;
}

const Vec3& LookLighting::indoor_ambient() {
    static const Vec3 value{0.36f, 0.37f, 0.43f};
    return value;
}

const Vec3& LookLighting::moon_light() {
    static const Vec3 value{0.50f, 0.58f, 0.80f};
    return value;
}

const Vec3& LookLighting::night_sky() {
    static const Vec3 value = outdoor_ambient() * Vec3{0.50f, 0.60f, 0.85f};
    return value;
}

const Vec3& LookLighting::night_ground() {
    static const Vec3 value = outdoor_ambient() * Vec3{0.28f, 0.28f, 0.32f};
    return value;
}

const Vec3& LookLighting::dusk_sun_light() {
    static const Vec3 value{1.10f, 0.70f, 0.42f};
    return value;
}

const Vec3& LookLighting::dusk_sky() {
    static const Vec3 value = outdoor_ambient() * Vec3{0.66f, 0.56f, 0.58f};
    return value;
}

const Vec3& LookLighting::dusk_ground() {
    static const Vec3 value = outdoor_ambient() * Vec3{0.34f, 0.28f, 0.24f};
    return value;
}

LightPreset LookLighting::preset_of(int map, bool outdoor) {
    return !outdoor ? LightPreset::Interior
           : DuskMaps::contains(map) ? LightPreset::Dusk
                                 : LightPreset::Night;
}

Vec3 LookLighting::moon_light_direction() {
    return -Level::moon_direction();
}

std::pair<float, float> LookLighting::relief_of(ReliefLevel level) {
    switch (level) {
        case ReliefLevel::Off:
            return {0.0f, 0.0f};
        case ReliefLevel::Low:
            return {1.0f, 1.0f};
        case ReliefLevel::Medium:
            return {1.6f, 1.8f};
        case ReliefLevel::High:
            break;
    }
    return {2.5f, 3.0f};
}

retroeng::render::Lighting LookLighting::for_preset(
    LightPreset preset, std::optional<Vec3> dusk_sun, float far, float exposure,
    ShadowQuality shadows, float ambient, bool occlusion, bool glow_on) {
    Vec3 direction;
    Vec3 sun;
    Vec3 sky;
    Vec3 ground;
    float mood = 0.0f;
    switch (preset) {
        case LightPreset::Night:
            direction = moon_light_direction();
            sun = moon_light() * moon_mood;
            sky = night_sky();
            ground = night_ground();
            mood = night_ambient_mood;
            break;
        case LightPreset::Dusk:
            direction = dusk_sun.value_or(moon_light_direction());
            sun = dusk_sun_light() * dusk_sun_mood;
            sky = dusk_sky();
            ground = dusk_ground();
            mood = dusk_ambient_mood;
            break;
        case LightPreset::Interior:
            direction = -Vec3::unit_y();
            sun = Vec3::zero();
            sky = indoor_ambient();
            ground = indoor_ambient();
            mood = interior_ambient_mood;
            break;
    }

    Lighting lighting(
        direction, sun, sky * (ambient * mood), ground * (ambient * mood),
        shadows, shadow_distance, glow_on ? glow : 0.0f, Vec4{}, 0.0f);
    lighting.sun_shadows = preset == LightPreset::Interior
                               ? retroeng::render::Shadows::Off
                               : retroeng::render::Shadows::On;
    // The lamps' shadowed slots (LampShadows picks the lamps), fading as they
    // change hands; past them the flash's, held between a burst's shots
    // (GitHub #61).
    const int flash_slots = LampShadows::flash_slots_for(shadows);
    const LampShadows::Site site = preset == LightPreset::Interior
                                       ? LampShadows::Site::Interior
                                       : LampShadows::Site::Outdoor;
    lighting.point_shadow_count =
        LampShadows::slots_for(shadows, site) + flash_slots;
    lighting.flash_shadow_slots = flash_slots;
    lighting.point_shadow_fade = LampShadows::fade_seconds;
    lighting.point_shadow_hold =
        flash_slots > 0 ? LampShadows::flash_hold_seconds : 0.0f;
    // The lamps' maps are read for every lit pixel in reach: one fetch
    // (measured a win); the sun keeps shadow_filter's.
    lighting.point_shadow_filter = retroeng::render::ShadowFilter::Single;
    lighting.up = Vec3::unit_y();
    lighting.exposure = exposure * exposure_mood;
    // The modern film look: AgX, the exposure adapting to the scene, the
    // preset's grade.
    lighting.tone_curve = retroeng::render::ToneCurve::AgX;
    lighting.auto_exposure = exposure_of(preset);
    lighting.irradiance_scale = bounce_of(preset) * ambient;
    lighting.grade = LookGrade::of(preset);
    if (preset == LightPreset::Night) {
        lighting.stars = StarField(star_brightness, Vec3::unit_y(),
                                   Level::moon_direction(), moon_clear_radius);
    }
    lighting.shadow_reach = far;
    // Faceted ground lit by smooth normals: no dark bands where its own
    // shadow meets the light.
    lighting.shadow_terminator = retroeng::render::ShadowTerminator::Fade;
    lighting.occlusion_radius = occlusion_radius;
    // The engine's own strengths (what ON keeps).
    const Lighting engine_defaults;
    lighting.occlusion_strength =
        occlusion ? engine_defaults.occlusion_strength : 0.0f;
    lighting.glow_intensity =
        glow_on ? engine_defaults.glow_intensity : 0.0f;
    return lighting;
}

retroeng::render::Lighting LookLighting::for_level(
    const Level& level, std::optional<Vec3> dusk_sun, float exposure,
    ShadowQuality shadows, float ambient, bool occlusion, bool glow_on) {
    retroeng::render::Lighting lighting =
        for_preset(preset_of(level.number(), level.outdoor()), dusk_sun,
                   level.far(), exposure, shadows, ambient, occlusion,
                   glow_on);
    lighting.clouds = sky_clouds(level);
    return lighting;
}

retroeng::render::Lighting LookLighting::for_level(
    const Level& level, const settings::MenuSettings& settings) {
    const Os os = retroeng::platform::os_info::current();
    Lighting lighting = for_level(
        level, level.dusk_sun_direction(), settings.gamma(), settings.shadows,
        settings.ambient_scale(), settings.ambient_occlusion, settings.glow);
    // The baked bounced light, where the map has one (else the even ambient).
    lighting.irradiance = level.irradiance();
    // The lamps' light in the air.
    lighting.volumetric =
        volumetric_of(preset_of(level.number(), level.outdoor()), os,
                      settings.shadows, settings.particles);
    // The map's captured probes on its glossy surfaces.
    lighting.reflections =
        reflections_of(level.reflection_probes().get(), os, settings.shadows,
                       settings.detail);
    const std::pair<float, float> relief = relief_of(settings.relief);
    lighting.surface_relief = settings.relief != ReliefLevel::Off;
    lighting.relief_strength = relief.first;
    lighting.relief_fill = relief.second;
    // Phones: 4 shadow fetches a pixel, not 9 (their texture rate and
    // bandwidth).
    lighting.shadow_filter = os == Os::Android
                                 ? retroeng::render::ShadowFilter::Narrow
                                 : retroeng::render::ShadowFilter::Wide;
    return lighting;
}

float LookLighting::bounce_of(LightPreset preset) {
    switch (preset) {
        case LightPreset::Night:
            return night_bounce;
        case LightPreset::Dusk:
            return dusk_bounce;
        case LightPreset::Interior:
            break;
    }
    return interior_bounce;
}

std::shared_ptr<const IrradianceVolume> LookLighting::floored(
    std::shared_ptr<const IrradianceVolume> volume, LightPreset preset) {
    if (volume == nullptr || preset != LightPreset::Interior) {
        return volume;
    }

    // The coefficients are private: edited in the saved form (to_bytes'
    // layout), each valid probe's constant terms raised to the floor.
    std::vector<std::uint8_t> bytes = volume->to_bytes();
    const std::uint16_t floor = half_float::from_float(interior_bounce_floor);
    const int probes = volume->probe_count();
    for (int probe = 0; probe < probes; probe++) {
        if (!volume->is_valid(probe)) {
            continue;
        }

        for (int colour = 0; colour < IrradianceVolume::colours; colour++) {
            if (volume->coefficients(probe, colour).x >= interior_bounce_floor) {
                continue;
            }
            const std::size_t at =
                volume_header +
                (static_cast<std::size_t>(probe) *
                     IrradianceVolume::probe_coefficients +
                 static_cast<std::size_t>(colour) * coefficients_a_colour) *
                    sizeof(std::uint16_t);
            bytes[at] = static_cast<std::uint8_t>(floor & 0xff);
            bytes[at + 1] = static_cast<std::uint8_t>(floor >> 8);
        }
    }
    return std::make_shared<const IrradianceVolume>(
        IrradianceVolume::from_bytes(bytes.data(), bytes.size()));
}

const AutoExposure& LookLighting::exposure_of(LightPreset preset) {
    static const AutoExposure night = exposure_at(0.017f);
    static const AutoExposure dusk = exposure_at(0.0375f);
    static const AutoExposure interior = exposure_at(0.024f);
    switch (preset) {
        case LightPreset::Night:
            return night;
        case LightPreset::Dusk:
            return dusk;
        case LightPreset::Interior:
            break;
    }
    return interior;
}

LookLighting::Haze LookLighting::haze_of(LightPreset preset) {
    switch (preset) {
        case LightPreset::Night:
            return Haze{0.00012f, Vec3{0.85f, 0.9f, 1.0f}, 0.3f, 3000.0f, 0.0f};
        case LightPreset::Dusk:
            return Haze{0.00005f, Vec3{1.0f, 0.9f, 0.8f}, 0.3f, 3000.0f, 0.3f};
        case LightPreset::Interior:
            break;
    }
    return Haze{0.00032f, Vec3{1.0f, 0.94f, 0.86f}, 0.3f, 2000.0f, 0.0f};
}

std::optional<VolumetricLight> LookLighting::volumetric_of(
    LightPreset preset, Os os, ShadowQuality shadows,
    ParticleLevel particles) {
    if (particles == ParticleLevel::Off) {
        return std::nullopt;
    }

    const Haze haze = haze_of(preset);
    VolumetricLight light(haze.density);
    light.colour = haze.colour;
    light.anisotropy = haze.anisotropy;
    light.distance = haze.distance;
    light.sun = haze.sun;
    // PARTICLES Low takes the cheap form: the shafts cost a mid GPU 6-8 ms
    // in MAP.011's corridor.
    const bool cheap = os == Os::Android || shadows == ShadowQuality::Off ||
                       particles == ParticleLevel::Low;
    light.quality = cheap ? VolumetricQuality::Low : VolumetricQuality::High;
    // The 2 best lamps' shafts, the rest unshadowed: measured a win over 4.
    light.marched_lights = marched_lamps;
    return light;
}

std::optional<Reflections> LookLighting::reflections_of(
    const Reflections::Probes* probes, Os os, ShadowQuality shadows,
    Detail detail) {
    if (probes == nullptr || probes->empty()) {
        return std::nullopt;
    }

    const bool cheap = os == Os::Android || shadows == ShadowQuality::Off ||
                       detail == Detail::Low;
    Reflections reflections(*probes);
    reflections.quality = cheap ? retroeng::render::ReflectionQuality::Low
                                : retroeng::render::ReflectionQuality::High;
    reflections.fade = reflection_fade;
    reflections.screen_roughness = screen_roughness;
    reflections.screen_distance = screen_distance;
    return reflections;
}

std::optional<retroeng::render::CloudLayer> LookLighting::sky_clouds(
    const Level& level) {
    const LightPreset preset =
        preset_of(level.number(), level.outdoor());
    if (preset == LightPreset::Night) {
        return StarrySky::clouds_of(NightSkyTable::at(level.number()),
                                    Level::moon_direction());
    }
    if (preset != LightPreset::Dusk) {
        return std::nullopt;
    }

    const SunsetLook look = SunsetTable::at(level.number());
    return SunsetSky::clouds_of(
        look, SunsetSky::sun_of(level.dusk_sun_direction(),
                                moon_light_direction(), look.sun_elevation));
}

retroeng::render::Material LookLighting::sprite_material(
    const retroeng::render::Material& material, Look look) {
    if (look != Look::Enhanced) {
        return material;
    }
    retroeng::render::Material lit = material;
    lit.shading = retroeng::render::Shading::Sprite;
    lit.sprite_light =
        retroeng::render::SpriteLight::Sun | retroeng::render::SpriteLight::Probe;
    return lit;
}

Vec4 LookLighting::sprite_tint(const Lighting& lighting) {
    const Vec3 light = (lighting.sky + lighting.ground) * 0.5f;
    return Vec4{retroeng::render::srgb::from_linear_value(light.x),
                retroeng::render::srgb::from_linear_value(light.y),
                retroeng::render::srgb::from_linear_value(light.z), 1.0f};
}

std::optional<Vec3> LookLighting::dusk_sun_direction(
    const Model3D& dome,
    const std::function<const TextureRecord*(int, int)>& record,
    const Palette& palette) {
    struct Sample {
        float luma;
        Vec3 direction;
    };
    std::vector<Sample> samples;
    for (const ModelFace& face : dome.faces()) {
        if (face.is_solid_colour()) {
            continue;
        }

        const TextureRecord* texture =
            record(face.texture_bank(), face.texture_record());
        if (texture == nullptr || texture->width <= 0 ||
            texture->height <= 0) {
            continue;
        }

        const std::vector<Vec2f> uvs =
            dome.face_uvs(face, texture->width, texture->height);
        for (const std::array<int, 3>& triangle : Model3D::triangle_fan(face)) {
            const int a = triangle[0];
            const int b = triangle[1];
            const int c = triangle[2];
            const Vec3 pa = to_vec3(Model3D::to_y_up(dome.vertices()[
                static_cast<std::size_t>(face.indices[static_cast<std::size_t>(a)])]));
            const Vec3 pb = to_vec3(Model3D::to_y_up(dome.vertices()[
                static_cast<std::size_t>(face.indices[static_cast<std::size_t>(b)])]));
            const Vec3 pc = to_vec3(Model3D::to_y_up(dome.vertices()[
                static_cast<std::size_t>(face.indices[static_cast<std::size_t>(c)])]));
            for (int i = 0; i <= sample_steps; ++i) {
                for (int j = 0; j <= sample_steps - i; ++j) {
                    const float u = static_cast<float>(i) / sample_steps;
                    const float v = static_cast<float>(j) / sample_steps;
                    const float w = 1.0f - u - v;
                    const Vec3 position = pa * w + pb * u + pc * v;
                    if (position.length_squared() < 1e-6f) {
                        continue;
                    }

                    const Vec2f& ua = uvs[static_cast<std::size_t>(a)];
                    const Vec2f& ub = uvs[static_cast<std::size_t>(b)];
                    const Vec2f& uc = uvs[static_cast<std::size_t>(c)];
                    const Vec2f uv{ua.x * w + ub.x * u + uc.x * v,
                                   ua.y * w + ub.y * u + uc.y * v};
                    const int x = wrap(
                        static_cast<int>(std::floor(uv.x * texture->width)),
                        texture->width);
                    const int y = wrap(
                        static_cast<int>(std::floor(uv.y * texture->height)),
                        texture->height);
                    const std::uint8_t index =
                        texture->pixels[static_cast<std::size_t>(y) *
                                            texture->width +
                                        x];
                    if (index == 0) {
                        continue;
                    }

                    samples.push_back(
                        {0.299f * static_cast<float>(palette.r(index)) +
                             0.587f * static_cast<float>(palette.g(index)) +
                             0.114f * static_cast<float>(palette.b(index)),
                         position.normalized()});
                }
            }
        }
    }

    if (samples.empty()) {
        return std::nullopt;
    }

    std::stable_sort(samples.begin(), samples.end(),
                     [](const Sample& p, const Sample& q) {
                         return q.luma < p.luma;
                     });
    const std::size_t take = std::max<std::size_t>(
        1, static_cast<std::size_t>(
               static_cast<float>(samples.size()) * bright_fraction));
    Vec3 sum;
    for (std::size_t k = 0; k < take; ++k) {
        sum += samples[k].direction * samples[k].luma;
    }

    if (sum.length_squared() < 1e-12f) {
        return std::nullopt;
    }

    return -clamp_elevation(sum.normalized());
}

Vec3 LookLighting::clamp_elevation(const Vec3& to_sun) {
    const Vec2 flat{to_sun.x, to_sun.z};
    Vec2 heading{1.0f, 0.0f};
    if (flat.length_squared() > 1e-12f) {
        const float length = std::sqrt(flat.length_squared());
        heading = Vec2{flat.x / length, flat.y / length};
    }
    constexpr float pi = 3.14159265358979323846f;
    const float elevation =
        std::asin(std::clamp(to_sun.y, -1.0f, 1.0f)) * 180.0f / pi;
    const float e =
        std::clamp(elevation, min_sun_elevation, max_sun_elevation) * pi /
        180.0f;
    return Vec3{heading.x * std::cos(e), std::sin(e), heading.y * std::cos(e)};
}

Vec4 LookLighting::haze_colour(const Palette& palette) {
    const int index = formats::HazeTable::haze_index;
    return Vec4{static_cast<float>(palette.r(index)) / 255.0f,
                static_cast<float>(palette.g(index)) / 255.0f,
                static_cast<float>(palette.b(index)) / 255.0f, 1.0f};
}

float LookLighting::cue_exponent(LightPreset preset) {
    return preset == LightPreset::Dusk ? dusk_cue_exponent : 1.0f;
}

}  // namespace skynet::enhanced
