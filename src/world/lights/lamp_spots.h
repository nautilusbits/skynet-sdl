#pragma once

// Port of SkyNet.Game/Enhanced/LampSpots.cs: spot lights for the enhanced
// look's lamps. An art lamp (EmissiveLamps) whose lit triangles face one way
// (LampLight::coherence at least min_coherence: a ceiling strip, a wall
// fitting, a street lamp's head) becomes a shadowless spot along the way they
// face, with a soft cone; a bulb or panel lit all round, a fire and a MAP light
// stay omni:
//
//   fire, no facing, coherence < 0.8, facing up ──► omni
//   facing down (ceiling, a street lamp's head) ────► spot along it, full to
//                                                     45°, dark at 88°
//   any other way (a wall fitting, lifted under
//   the top) ───────────────────────────────────────► spot along it, full to
//                                                     35°, dark at 85°
//
// lights/lamps.json in a mod (docs/modding.md) overrides any of it:
//
//   { "lamps": [ { "map": 210, "key": 12345, "model": "LAMP01",
//                  "texture": 26626, "kind": "spot",
//                  "direction": [0, -1, 0], "cone": 60, "inner": 30,
//                  "colour": [1, 0.9, 0.7], "intensity": 0.12,
//                  "range": 900 } ] }
//
// Every member is optional; the rows apply in order, a later one over an
// earlier one.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/point_light.h"

#include "formats/game_data.h"
#include "world/lights/emissive_lamps.h"

namespace skynet::lights {

using retroeng::Vec3;

/// What an override makes a light.
enum class LampKind { Omni, Spot };

/// One row of lights/lamps.json: which lights (every selector given must
/// match; none given: every lamp) and what it sets (nullopt: as derived).
struct LampOverride {
    /// The map number (MAP.NNN).
    std::optional<int> map;
    /// The placed record's MAP file offset (an art lamp's mesh, a map light's
    /// record).
    std::optional<int> key;
    /// The art lamp's model name (no ".3D", any case). A map light has none: a
    /// row naming a model or a texture never matches one.
    std::optional<std::string> model;
    /// The art lamp's main texture word (bank << 7 | record).
    std::optional<int> texture;
    std::optional<LampKind> kind;
    std::optional<Vec3> direction;
    /// A spot's outer half angle, degrees; `inner` where it is full.
    std::optional<float> cone;
    std::optional<float> inner;
    /// The colour, sRGB 0-1.
    std::optional<Vec3> srgb;
    /// The intensity at 150 u (energy_at_ref).
    std::optional<float> intensity;
    std::optional<float> range;
    /// With `texture`: its texels at or over this brightness (0-1) are lit,
    /// making a texture just under the classifier's cut a lamp (read when the
    /// map is baked, from the game's shipped rows: LampSpots::shipped).
    std::optional<float> cut;

    /// Whether it applies to a light of `map`, record `key`, `model` (nullopt:
    /// a map light) and `texture`.
    bool matches(int map, int key, const std::optional<std::string>& model,
                 int texture) const;
};

/// One row of a lights file's "lights": an omni placed by hand in a room the
/// art leaves dark. nullopt: the art lamps' (EmissiveLamps::colour,
/// intensity_at_ref, LampSpots::hand_range).
struct HandLight {
    int map = 0;
    /// World position (Y up, as `tp` takes it).
    Vec3 position;
    std::optional<Vec3> srgb;
    std::optional<float> intensity;
    std::optional<float> range;
};

class LampSpots {
public:
    static constexpr std::string_view file_name = "lights/lamps.json";
    /// The least LampLight::coherence a spot needs.
    static constexpr float min_coherence = 0.8f;
    /// A lamp facing down at least this much (-Y of its facing) is a ceiling
    /// lamp.
    static constexpr float ceiling_down = 0.5f;
    static constexpr float ceiling_inner = 45.0f;
    static constexpr float ceiling_outer = 88.0f;
    static constexpr float wall_inner = 35.0f;
    static constexpr float wall_outer = 85.0f;
    /// A forced spot without a direction known points down with this cone.
    static constexpr float default_inner = 35.0f;
    static constexpr float default_outer = 75.0f;
    /// A hand light's range when its row gives none.
    static constexpr float hand_range = 900.0f;

    /// Whether an art lamp is derived a spot (above). A floor panel's lamp
    /// stays omni: a spot along its facing lit the ceiling only.
    static bool is_spot(const LampLight& lamp);

    /// A lamp's light: `colour` (linear) at its place, a spot when is_spot.
    static retroeng::render::PointLight derive(const LampLight& lamp,
                                               const Vec3& colour);

    /// The rows that apply to a light, in order.
    static std::vector<LampOverride> rows_for(const std::vector<LampOverride>& rows,
                                              int map, int key,
                                              const std::optional<std::string>& model,
                                              int texture);

    /// A light with a row applied. `facing`: the way its art faces (a forced
    /// spot with no direction takes it, else down).
    static retroeng::render::PointLight apply(
        const retroeng::render::PointLight& light, const LampOverride& row,
        const Vec3& facing = Vec3::zero());

    /// Reads a lights/lamps.json; throws retroeng::JsonDataException when it
    /// does not read.
    static std::vector<LampOverride> parse(std::string_view utf8);

    /// Reads a lights file's hand lights (HandLight); throws
    /// retroeng::JsonDataException when they do not read.
    static std::vector<HandLight> lights(std::string_view utf8);

    /// The game's shipped rows (assets/lights, embedded; none for a game without
    /// a file). Only their texture cuts are read, when a map is baked.
    static std::vector<LampOverride> shipped(formats::GameKind game);

    /// The game's shipped hand lights (assets/lights), read when a map is baked.
    static std::vector<HandLight> shipped_lights(formats::GameKind game);

    /// What a map's bake reads of the shipped rows, as text: its hand lights
    /// and the texture cuts that reach it (a map block's input: a changed row
    /// bakes only the maps it touches). e.g. "light 1824,105,-2304 - - -",
    /// "cut 49035 0.55".
    static std::string shipped_rows_of(formats::GameKind game, int map);

    /// The rows of the mounted mods' file (the highest mod with it wins); none
    /// without one, or when it does not read (logged).
    static const std::vector<LampOverride>& current();

    /// The hand lights of the mounted mods' file (as current()).
    static const std::vector<HandLight>& current_lights();
};

}  // namespace skynet::lights
