#pragma once
// Port of SkyNet.Game/Enhanced/IrradianceScene.cs: a map's irradiance bake
// input (irradiance_bake::bake), from its baked block:
//
//   block.world (props, walls; no doors, movers, robots, sprites) --+
//   block.terrain outdoors, cut to the built area -------------------+-> BakeMesh:
//       front = the drawn side, albedo = the record's mean linear colour,
//       emission = its lit texels' (EmissionClassifier)
//   LevelLights: map lights that start on, art lamps, fires at their mean
//       flicker -> lamps
//   LightPreset: night = moon + night sky, dusk = sun + dusk sky,
//       interior = no sun, a dim sky
//   box of the built area (+ margin outdoors) -> spacing >= min_spacing,
//       <= probe_budget probes
//
// The doors and movers are left out (dynamic): the bake sees every door open.

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/irradiance_bake.h"
#include "retroeng/render/point_light.h"
#include "retroeng/render/vertex.h"
#include "render/enhanced/look_lighting.h"

namespace skynet::formats {
class GameData;
class MapFile;
class Palette;
}  // namespace skynet::formats

namespace skynet {
struct TerrainGeometry;
}  // namespace skynet

namespace skynet::baking {
class MapBlock;
}  // namespace skynet::baking

namespace skynet::enhanced {

/// What an irradiance bake of one map takes: its static triangles with their
/// albedo and emission, its steady lamps, the volume and the sky.
struct IrradianceInput {
    int map = 0;
    LightPreset preset = LightPreset::Interior;
    std::vector<retroeng::render::BakeMesh> meshes;
    std::vector<retroeng::render::PointLight> lamps;
    retroeng::render::IrradianceBakeSettings settings;
    /// The triangles in `meshes`.
    int triangles = 0;
};

/// Bake positions and indices, each triangle wound to its drawn side.
struct BakeTriangles {
    std::vector<Vec3> positions;
    std::vector<int> indices;
};

/// Probes an axis of a volume.
struct ProbeGrid {
    int x = 0;
    int y = 0;
    int z = 0;
};

class IrradianceScene {
public:
    /// The closest probes (world units): about a metre (the soldier's eye is
    /// 75 u up).
    static constexpr float min_spacing = 48.0f;
    /// The spacing is a multiple of this (units).
    static constexpr float spacing_step = 8.0f;
    /// Probes at most: about 2 MB saved at 25 bytes a probe.
    static constexpr int probe_budget = 80000;
    /// Outdoors, the ground and air kept round the placed meshes (units).
    static constexpr float outdoor_margin = 512.0f;
    /// Outdoors, the air kept above the highest mesh (units).
    static constexpr float outdoor_headroom = 256.0f;
    /// Rays a probe and bounces: the engine's defaults, measured <~ 1 min a map.
    static constexpr int rays = 128;
    static constexpr int bounces = 2;
    /// Interiors: what a ray leaving the map sees (a gap to the void), the old
    /// ambient dimmed.
    static constexpr float interior_sky_share = 0.25f;
    /// The emissive art's own glow: its lit texels' mean colour times their
    /// share, scaled.
    static constexpr float emission_gain = 1.0f;

    /// The bake input of MAP.`number` from its block; nullopt when it has no
    /// triangles. Throws when the data has no palette.
    static std::optional<IrradianceInput> build(const formats::GameData& data,
                                                const baking::MapBlock& block,
                                                const formats::MapFile& map,
                                                int number);

    /// The bake's volume, light and effort for a preset (LookLighting's sun
    /// and sky at their moods; interiors no sun and a dim sky).
    static retroeng::render::IrradianceBakeSettings settings_for(
        LightPreset preset, const Vec3& min, const Vec3& max, float spacing,
        std::optional<Vec3> dusk_sun);

    /// The probes' spacing for a box: at least min_spacing, a multiple of
    /// spacing_step, wide enough that the probes stay within probe_budget and
    /// IrradianceVolume::max_probes_per_axis an axis. Nullopt for a box no
    /// map spans (not finite, or wider than any map).
    static std::optional<float> spacing_for(const Vec3& min, const Vec3& max);

    /// Probes an axis over `size` (the engine's rule: from the minimum every
    /// spacing up to the maximum, at least two).
    static ProbeGrid probes_of(const Vec3& size, float spacing);

    /// A record's mean linear colour, its transparent texels (index 0) left
    /// out; black when none is left.
    static Vec3 albedo(const std::uint8_t* pixels, std::size_t count,
                       const formats::Palette& palette);

    /// A record's glow: its lit texels' mean colour (linear) times their
    /// share, when the classifier calls it a lamp; zero otherwise. E.g. a
    /// strip light 10 % lit white: 0.1.
    static Vec3 emission(const std::uint8_t* pixels, std::size_t count,
                         const formats::Palette& palette,
                         const std::vector<bool>& lit_table);

    /// Renderer triangles as bake positions and indices, each wound so that
    /// cross(b - a, c - a) points to its drawn side (its vertices' normal);
    /// `keep` filters triangles by their centre (null: all). Nullopt when none
    /// is kept.
    static std::optional<BakeTriangles> mesh(
        const std::vector<retroeng::render::Vertex>& vertices,
        const std::vector<std::uint32_t>& indices,
        const std::function<bool(const Vec3&)>& keep);

    /// An outdoor volume: the placed meshes' footprint grown by
    /// outdoor_margin, from the lowest ground in it up to outdoor_headroom
    /// over the highest of mesh and ground.
    static std::pair<Vec3, Vec3> outdoor(const Vec3& min, const Vec3& max,
                                         const TerrainGeometry* ground);

    /// The box round `points`; nullopt when there is none.
    static std::optional<std::pair<Vec3, Vec3>> box(
        const std::vector<Vec3>& points);
};

}  // namespace skynet::enhanced
