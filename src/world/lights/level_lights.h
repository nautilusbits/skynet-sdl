#pragma once

// Port of SkyNet.Game/Enhanced/LevelLights.cs: the level's own point lights in
// the enhanced look, made once per map and lit each frame.
//
//   MAP variant 2 (every map) -- range |enable|*10, energy intensity/14
//        +-- indoors: capped at 0.3 at 150 u
//        +-- outdoors: street lamps, *0.35, 0.15-0.9, warm;
//            at a lamp post: a spot down from its head (MastLamps)
//      live: on/off (toggle, flicker, strobe) and the intensity acts *(1 +- f)
//            from the behaviour
//   EmissiveLamps::for_map -- art lamps (steady) + fire lamps
//                             (* flicker_scale each frame)
//      art lamps facing one way lit as spots (LampSpots); a mod's
//      lights/lamps.json overrides any light
//
// The art lamps (EmissiveLamps) and the lamp post floodlights (MastLamps) come
// with those modules; this holds the map lights and the behaviour's live state.
// Ported from the Godot port's ENHANCED _place_map_lights / _light_step
// (main.gd, action_system.gd, removed in git 3dfe3b6). Godot later raised an
// interior light's cap for a fixture with room around it
// (_fit_map_light_energy, a ray probe in six directions): not ported, every
// interior light keeps the flat cap. Godot's colours are sRGB (its Color); they
// are linear here.

#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/point_light.h"

#include "world/lights/lamp_spots.h"

namespace skynet::formats {
class GameData;
class MapFile;
}

namespace skynet::behaviour {
class LevelBehaviour;
}

namespace skynet::lights {

using retroeng::Vec3;

/// What the level's behaviour says about a variant-2 light now (the live
/// behaviour implements it through BehaviourLights): whether it tracks the
/// light (a light with a light act), and then whether it is on and its intensity
/// word.
class LightStates {
public:
    virtual ~LightStates() = default;

    virtual bool tracks(int offset) const = 0;
    virtual bool on(int offset) const = 0;
    virtual int intensity(int offset) const = 0;
};

/// The live behaviour's light state: toggle (act 0x01), flicker / strobe
/// (0x02 / 0x03) and the intensity acts 0x0C+.
class BehaviourLights final : public LightStates {
public:
    explicit BehaviourLights(const behaviour::LevelBehaviour& behaviour)
        : behaviour_(&behaviour) {}

    bool tracks(int offset) const override;
    bool on(int offset) const override;
    int intensity(int offset) const override;

private:
    const behaviour::LevelBehaviour* behaviour_;
};

/// One variant-2 map light as the enhanced look lights it.
struct MapLight {
    /// Its MAP file offset (the behaviour's key).
    int offset = 0;
    /// World position (Y up).
    Vec3 position;
    /// Linear colour.
    Vec3 colour;
    /// From the enable word (light_falloff::map_light_range).
    float range = 0.0f;
    /// The energy while its intensity word is `intensity_word`.
    float energy = 0.0f;
    /// The intensity word the map gives it (the intensity acts scale from it).
    int intensity_word = 0;
    /// The enable word is positive.
    bool starts_on = false;
    /// A lamp post's floodlights lit in its place (MastLamps; empty: the light
    /// itself).
    std::vector<retroeng::render::PointLight> heads;
};

class LevelLights {
public:
    /// main.gd MAP_LIGHT_MAX_ENHANCED: an interior map light's cap, intensity
    /// at 150 u.
    static constexpr float map_light_max_enhanced = 0.3f;
    /// main.gd OUTDOOR_LAMP_SCALE and its clamp: the street lamps are accents.
    static constexpr float outdoor_lamp_scale = 0.35f;
    static constexpr float outdoor_lamp_min = 0.15f;
    static constexpr float outdoor_lamp_max = 0.9f;
    /// The classifier's lit-fraction cap for the art lamps (EmissiveLamps):
    /// 0.25 instead of EmissionClassifier's emission_max (MAP.214's corridor
    /// strips are 22.9 % lit read 1:1; Godot read them shrunk and took them).
    static constexpr float art_lamp_max_fraction = 0.25f;

    /// main.gd LAMP_COLOR (sRGB): the outdoor lamps' sodium warmth.
    static Vec3 outdoor_lamp_srgb();

    /// The map lights of a loaded map (the art and fire lamps come with
    /// EmissiveLamps).
    explicit LevelLights(std::vector<MapLight> map);

    /// A map's lights and lamps. `map_number`: the map (for the overrides that
    /// name one; -1: those never match). `overrides`: null: LampSpots::current().
    LevelLights(std::vector<MapLight> map, std::vector<LampLight> lamps,
                int map_number = -1,
                const std::vector<LampOverride>* overrides = nullptr);

    /// The lights lit as spots: art lamps derived or overridden, map lights
    /// overridden (LampSpots).
    int spot_count() const { return spot_count_; }

    const std::vector<MapLight>& map_lights() const { return map_; }
    /// The art lamps (steady) and the fire lamps (flicker).
    const std::vector<LampLight>& lamps() const { return lamps_; }

    /// Every variant-2 light of a map, the ones that start off included (a
    /// chain may switch them on): indoors at most map_light_max_enhanced at
    /// 150 u, white; outdoors the street lamps' *outdoor_lamp_scale in
    /// outdoor_lamp_min..outdoor_lamp_max, warm.
    static std::vector<MapLight> map_lights_of(const formats::MapFile& map);
    /// map_lights_of() with an outdoor map's lamp posts lit from their heads
    /// (MastLamps; `data` null: as placed).
    static std::vector<MapLight> map_lights_of(const formats::MapFile& map,
                                               const formats::GameData* data,
                                               int number);

    /// A map light's energy now: off -> 0; else its energy scaled as its
    /// intensity word was by the intensity acts.
    static float energy_now(const MapLight& light,
                            const LightStates* states);

    /// Adds the level's lights that shine now to `into`: the map lights by
    /// `states`. `seconds` drives the fire lamps' flicker (EmissiveLamps).
    void append(std::vector<retroeng::render::PointLight>& into, float seconds,
                const LightStates* states) const;

    /// The lights a bake sees (IrradianceScene): the map lights that start on,
    /// the art lamps, the fires at their mean flicker
    /// (EmissiveLamps::mean_flicker).
    void append_steady(std::vector<retroeng::render::PointLight>& into) const;

    /// A Godot (sRGB) colour in linear light.
    static Vec3 linear(const Vec3& srgb);

private:
    std::vector<MapLight> map_;
    std::vector<LampLight> lamps_;
    /// Each lamp's light as lit (spot or omni, overrides applied); a fire's
    /// energy flickers on it.
    std::vector<retroeng::render::PointLight> lamp_lights_;
    /// Each map light's override applied to its light at its own energy (null:
    /// none); its energy is scaled live by the behaviour.
    std::vector<std::optional<retroeng::render::PointLight>> map_lights_;
    int spot_count_ = 0;
};

}  // namespace skynet::lights
