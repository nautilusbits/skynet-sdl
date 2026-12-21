#pragma once

// Port of SkyNet.Game/Enhanced/LookLighting.cs: the enhanced look's light per
// map (the renderer's Lighting): night maps lit by the moon, the dusk maps by
// a low warm sun where their dome's sky is brightest, interiors by an even
// ambient and (later) their own lamps. The haze is the level's depth cue, so
// the lighting's own stays off.
//
//   night:    moon (pale blue) along -moon_direction  ┐
//   dusk:     warm sun from the dome's bright texels  ┼ + sky / ground
//   interior: no sun, indoor_ambient                  ┘   hemisphere -> Lighting
//                                                         exposure = auto x
//                                                         BRIGHTNESS, AgX, grade
//   baked bounced light (Level::irradiance()) -> in place of the hemisphere
//                                                where it reaches
//
// for_level(level, dusk_sun, ...) takes the dusk sun the caller found
// (dusk_sun_direction) and the level's far clip itself; for_level(level,
// settings) is the C# For(Level, MenuSettings).

#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "retroeng/core/math.h"
#include "retroeng/platform/display.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/material.h"
#include "retroeng/render/reflection_probe.h"
#include "retroeng/render/volumetric_light.h"
#include "core/look.h"
#include "core/options.h"

namespace skynet::formats {
class Model3D;
class Palette;
struct TextureRecord;
}  // namespace skynet::formats

namespace skynet {
class Level;
enum class Detail;
}

namespace skynet::settings {
struct MenuSettings;
}  // namespace skynet::settings

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::Vec4;

/// The kinds of light a SkyNET map gets in the enhanced look.
enum class LightPreset { Night, Dusk, Interior };

class LookLighting {
public:
    /// The Godot port's outdoor ambient (main.gd OUTDOOR_AMBIENT, git
    /// 3dfe3b6^): the reference the night and dusk hemispheres are scaled from.
    static const Vec3& outdoor_ambient();
    /// The Godot port's enhanced interior ambient (main.gd
    /// INDOOR_AMBIENT_ENHANCED).
    static const Vec3& indoor_ambient();

    /// Moonlight: pale blue (linear).
    static const Vec3& moon_light();
    /// The night sky's light from above (dark sky blue) and the ground's.
    static const Vec3& night_sky();
    static const Vec3& night_ground();

    /// The dusk sun (warm) and its hemisphere.
    static const Vec3& dusk_sun_light();
    static const Vec3& dusk_sky();
    static const Vec3& dusk_ground();

    /// The dusk sun's height is kept between these (degrees): a sun on the
    /// horizon would leave every slope facing away black and throw shadows
    /// past the far clip.
    static constexpr float min_sun_elevation = 15.0f;
    static constexpr float max_sun_elevation = 60.0f;

    /// The ambient occlusion's radius (SkyNET units: about a doorway's depth).
    static constexpr float occlusion_radius = 70.0f;
    /// The end of the sun's first shadow cascade (view depth, units); the last
    /// ends at the level's far clip (Lighting::shadow_reach).
    static constexpr float shadow_distance = 600.0f;
    /// The glow everything bright gets a little of (post.hlsl).
    static constexpr float glow = 0.08f;

    /// The mood: the enhanced look darker than the Godot port's light it
    /// started from; the night a moonlit one (cool fill and moon raised so
    /// facades read, owner 2026-12-09). The light all around (sky / ground
    /// hemisphere, an interior's ambient) and the moon / sun are scaled;
    /// the point lights (lamps, fires, muzzle flashes, explosions) keep their
    /// energy, so they stand out more, and the HUD (the canvas) is not exposed
    /// at all. BRIGHTNESS and AMBIENT still scale on top. The exposure's mood is the auto exposure's key now
    /// (exposure_mood 1: the presets' own).
    static constexpr float night_ambient_mood = 1.1f;
    static constexpr float dusk_ambient_mood = 0.7f;
    static constexpr float interior_ambient_mood = 0.45f;
    static constexpr float moon_mood = 1.3f;
    static constexpr float dusk_sun_mood = 0.85f;
    static constexpr float exposure_mood = 1.0f;

    /// The baked bounced light's strength per preset
    /// (Lighting::irradiance_scale, times AMBIENT). The bake is the frame's own
    /// light: bounced ~ 0.1 x direct, as the DOS art's albedo (~0.13) gives.
    /// Interiors lift it x3 (first baked in at x8, which lit the rooms
    /// evenly), so the shadowed lamps light the room with darkness between.
    static constexpr float night_bounce = 1.0f;
    static constexpr float dusk_bounce = 1.0f;
    static constexpr float interior_bounce = 3.0f;

    /// The preset's interior_bounce, night_bounce or dusk_bounce.
    static float bounce_of(LightPreset preset);

    /// An interior's baked bounced light at least this (each colour's
    /// constant term, before irradiance_scale). A roofed room no lamp
    /// reaches bakes ~0.0005 against ~0.035 in lit ones (Future Shock
    /// MAP.353): black ambient shows nothing at any exposure, and a higher
    /// exposure cap would brighten lit rooms too.
    static constexpr float interior_bounce_floor = 0.03f;

    /// `volume` with its valid probes raised to interior_bounce_floor in an
    /// interior; other presets and null as given.
    static std::shared_ptr<const retroeng::render::IrradianceVolume> floored(
        std::shared_ptr<const retroeng::render::IrradianceVolume> volume,
        LightPreset preset);

    /// The preset's auto exposure (AgX curve): the scene's log-mean luminance
    /// taken to key, the gain kept in min..max. The keys sit far below mid
    /// grey (0.18): the art is dark and the look moody; a key of 0.18 would
    /// light every map like noon. Night lowest, so the dark stays dark and the
    /// lamps stand out; interiors moody but readable; dusk the brightest. Max
    /// 1.25 keeps a dark room dark (the owner found 2 lit the maps too
    /// evenly); min 0.25 lets a blast or a lit hall darken the view. The
    /// same instance every call.
    static const retroeng::render::AutoExposure& exposure_of(
        LightPreset preset);

    /// The lit haze per preset (VolumetricLight): a dusty interior, a light
    /// cool haze at night, a thinner warm one at dusk with a share of the
    /// sun's shafts. Densities are per unit (a room is ~1000 u: the interior's
    /// dims what is 1000 u off by ~27 %); the aim is the lamps' pools and
    /// shafts in the air, not fog.
    struct Haze {
        float density = 0.0f;
        Vec3 colour;
        float anisotropy = 0.0f;
        float distance = 0.0f;
        float sun = 0.0f;
    };

    /// The preset's lit haze.
    static Haze haze_of(LightPreset preset);

    /// The shadowed lamps the haze marches (VolumetricLight::marched_lights).
    static constexpr int marched_lamps = 2;

    /// The preset's lit haze on `os`, by PARTICLES: none Off; the unshadowed
    /// closed form (Low, quarter resolution) at Low, on phones or without
    /// shadowed lights to march through; else shadowed shafts (High).
    static std::optional<retroeng::render::VolumetricLight> volumetric_of(
        LightPreset preset, retroeng::platform::Os os,
        retroeng::render::ShadowQuality shadows, ParticleLevel particles);

    /// The reflections' fade into a probe's box (units) and, on High, how
    /// rough a surface still takes the screen's reflections and how far their
    /// rays go (units: a large room).
    static constexpr float reflection_fade = 64.0f;
    static constexpr float screen_roughness = 0.5f;
    static constexpr float screen_distance = 1500.0f;

    /// The map's reflections from its probes (Level::reflection_probes()):
    /// the probes and the screen's half-resolution reflections (High) on
    /// desktop; the probes alone (Low) on phones and where the player asked
    /// for the cheap look (SHADOWS Off, DETAIL Low). None without probes.
    static std::optional<retroeng::render::Reflections> reflections_of(
        const retroeng::render::Reflections::Probes* probes,
        retroeng::platform::Os os, retroeng::render::ShadowQuality shadows,
        Detail detail);

    /// The night sky's star field: its brightness, and the disc round the moon
    /// kept clear (radians: the moon's half width, 57 texels / 200 / 2, and a
    /// margin).
    static constexpr float star_brightness = 1.0f;
    static constexpr float moon_clear_radius = 0.16f;

    /// A map's preset: indoors interior; outdoors dusk on the dome's maps, else
    /// night.
    static LightPreset preset_of(int map, bool outdoor);

    /// The way the moonlight goes: away from the moon (DOS's light vector is
    /// -1/64 of the moon sprite's).
    static Vec3 moon_light_direction();

    /// SURFACE RELIEF's level as the relief maps' tilt scale and the ambient's
    /// fill tilt; off: no relief.
    static std::pair<float, float> relief_of(ReliefLevel level);

    /// The light of a preset: its sun, its hemisphere, its far clip as the
    /// shadows' reach, `exposure` as the exposure (1: as is). `shadows`: the
    /// sun's outdoors, the shadowed point lights' everywhere (interiors have
    /// no sun: its cascades off, the lamps' and the flash's shadows on).
    static retroeng::render::Lighting for_preset(
        LightPreset preset, std::optional<Vec3> dusk_sun, float far,
        float exposure,
        retroeng::render::ShadowQuality shadows =
            retroeng::render::ShadowQuality::High,
        float ambient = 1.0f, bool occlusion = true, bool glow_on = true);

    /// The level's light: its preset, `dusk_sun` from dusk_sun_direction(), its
    /// far clip, and its own thin cloud deck (a dusk map's, a night map's; none
    /// indoors).
    static retroeng::render::Lighting for_level(
        const Level& level, std::optional<Vec3> dusk_sun, float exposure,
        retroeng::render::ShadowQuality shadows =
            retroeng::render::ShadowQuality::High,
        float ambient = 1.0f, bool occlusion = true, bool glow_on = true);

    /// The level's light as ENHANCED OPTIONS set it: the above with
    /// BRIGHTNESS, SHADOWS, AMBIENT, AMBIENT OCCLUSION and GLOW, SURFACE
    /// RELIEF, the level's baked bounced light and reflection probes, and the
    /// lit haze (PARTICLES); phones filter the shadows narrow.
    static retroeng::render::Lighting for_level(
        const Level& level, const settings::MenuSettings& settings);

    /// The map's own thin cloud deck: a dusk map's (SunsetSky::clouds_of()), a
    /// night map's (StarrySky::clouds_of()); nullopt indoors.
    static std::optional<retroeng::render::CloudLayer> sky_clouds(
        const Level& level);

    /// A billboard's light: it carries no normal (it turns to the camera), so
    /// it takes the hemisphere at a level face (half sky, half ground) and no
    /// sun, as an sRGB tint for Shading::Sprite (linear light up to 1; brighter
    /// is clamped).
    static Vec4 sprite_tint(const retroeng::render::Lighting& lighting);

    /// A billboard's material in `look`: the enhanced look's lit by the sun,
    /// its shadow and the baked light at the card (GitHub #62), its colour
    /// only a tint; the original's as is.
    static retroeng::render::Material sprite_material(
        const retroeng::render::Material& material, Look look);

    /// The way the dusk sunlight goes: from the luminance-weighted direction
    /// of the brightest 1 % of the dome's texels (every textured face sampled
    /// on a barycentric grid; the dome is centred on the eye, so a point's
    /// position is its direction), its height kept within the allowed band.
    /// Null when the dome has no textured face. `record` gives a texture's
    /// record, or null.
    static std::optional<Vec3> dusk_sun_direction(
        const formats::Model3D& dome,
        const std::function<const formats::TextureRecord*(int, int)>& record,
        const formats::Palette& palette);

    /// A direction towards the sun with its height kept within the allowed
    /// band.
    static Vec3 clamp_elevation(const Vec3& to_sun);

    /// The level's depth cue as the enhanced look's haze: towards the palette's
    /// haze colour (linear; HazeTable's haze index; Fog takes it sRGB and the
    /// shader decodes it to linear) from the cue start to the far clip,
    /// nothing beyond (DOS's view distance).
    static Vec4 haze_colour(const formats::Palette& palette);

    /// The dusk depth cue's curve (Fog::exponent): thin near, thick only far,
    /// so the hills read in layers before the horizon's haze takes them.
    static constexpr float dusk_cue_exponent = 3.0f;

    /// The preset's depth cue curve: dusk_cue_exponent at dusk, else 1
    /// (linear, as DOS).
    static float cue_exponent(LightPreset preset);
};

}  // namespace skynet::enhanced
