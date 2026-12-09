#pragma once

// Port of SkyNet.Game/Enhanced/{SunsetSky,SunsetTable}.cs: a dusk map's sky in
// the enhanced look (the dusk maps, DuskMaps::contains()), in place of the DOS dome:
// a sphere round the eye coloured per vertex, its pole at the sun so the glow is
// finely cut.
//
//   zenith ---- dark
//      |  smooth
//   low (~12 deg) --- deep red          +- glow: core round the sun + a wide band
//      |                                |  along the horizon under it, nothing
//   horizon --- Horizon == the fog's     |  below the horizon
//      |        colour (the far terrain |
//   below ----- Horizon                +-  fades into the same colour: no band)
//
// The table "skies": one row per map, a mod rule (no shipped file: the game's
// own rows are DuskMaps::all() with SunsetLook::defaults()). A row of a
// decade's first map (250) covers the decade; a row of an exact map wins.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/vertex.h"
#include "data/table_rows.h"
#include "render/enhanced/cloud_drift.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::Vec4;

/// A dusk map's sky in the enhanced look (sRGB colours 0-1, angles in degrees):
/// the gradient from the horizon up, the sunset's glow, and a thin cloud deck
/// lit from the sun's side.
struct SunsetLook {
    /// The sky at the horizon and below it: the haze the terrain fades into.
    Vec3 horizon;
    /// The deep red a little over the horizon (SunsetSky::low_elevation).
    Vec3 low;
    /// The sky straight up.
    Vec3 zenith;
    /// The sunset's glow round the sun and along the horizon under it.
    Vec3 glow;
    /// How high the glow's centre stands (degrees; the light keeps its own
    /// height).
    float sun_elevation = 3.0f;
    /// The glow's half width along the horizon (degrees).
    float glow_width = 38.0f;
    /// The cloud deck's cover (0: none).
    float cover = 0.3f;
    /// The deck's colour (sRGB).
    Vec3 clouds;

    /// The look kept from the DOS dome SKY_SKY.3D: its band's red at the horizon
    /// (palette 18 / band about (125, 16, 10) below, (80, 9, 8) at eye height),
    /// its top cap (palette 26, (59, 8, 7)) darkened at the zenith, the glow
    /// where its bright texels are.
    static SunsetLook defaults();

    bool operator==(const SunsetLook& other) const {
        return horizon == other.horizon && low == other.low &&
               zenith == other.zenith && glow == other.glow &&
               sun_elevation == other.sun_elevation &&
               glow_width == other.glow_width && cover == other.cover &&
               clouds == other.clouds;
    }
    bool operator!=(const SunsetLook& other) const {
        return !(*this == other);
    }
};

/// A sky sphere's vertices and triangles.
struct SkyMesh {
    std::vector<retroeng::render::Vertex> vertices;
    std::vector<std::uint16_t> indices;
};

class SunsetSky {
public:
    /// Where SunsetLook::low is reached, and where the zenith's colour is
    /// (degrees).
    static constexpr float low_elevation = 12.0f;
    static constexpr float zenith_elevation = 80.0f;
    /// The sphere's distance from the eye (units; inside the far clip, drawn
    /// without depth).
    static constexpr float radius = 1000.0f;
    /// The sphere's rings out from the sun and segments round it.
    static constexpr int rings = 64;
    static constexpr int segments = 96;
    /// The rings crowd towards the sun by this power (a fine core).
    static constexpr float ring_crowding = 1.6f;
    /// The glow's core: its brightness and width (the cosine's power).
    static constexpr float core_strength = 3.5f;
    static constexpr float core_power = 900.0f;
    /// The halo round the sun: its brightness and width.
    static constexpr float halo_strength = 1.3f;
    static constexpr float halo_power = 18.0f;
    /// The band along the horizon: its brightness and how fast it thins upward
    /// (degrees).
    static constexpr float band_strength = 1.0f;
    static constexpr float band_height = 9.0f;
    /// The glow fades in across the horizon (degrees under to over it).
    static constexpr float glow_floor = -1.5f;
    static constexpr float glow_full = 1.0f;

    /// The way to the sun the glow centres on: the light's heading (`light`,
    /// the way it goes; null: `fallback`'s), at `elevation` degrees.
    static Vec3 sun_of(const std::optional<Vec3>& light, const Vec3& fallback,
                       float elevation);

    /// The sky's linear colour seen along `way` (unit) with the sun along
    /// `sun`.
    static Vec3 colour_at(const SunsetLook& look, const Vec3& way,
                          const Vec3& sun);

    /// The sky sphere: `rings` rings out from the sun (its pole) to the far
    /// pole, `segments` round, each vertex coloured by colour_at().
    static SkyMesh mesh(const SunsetLook& look, const Vec3& sun);

    /// The fog's colour (sRGB, as Fog::colour takes it): the sky's at the
    /// horizon.
    static Vec4 haze_of(const SunsetLook& look);

    /// The thin deck over the dusk sky: its colour from the look, lit from
    /// under on the sun's side by the glow; nullopt without cover.
    static std::optional<retroeng::render::CloudLayer> clouds_of(
        const SunsetLook& look, const Vec3& sun);

    /// The deck's height and cell (units), its noise octaves, and the glow's
    /// light under it.
    static constexpr float cloud_height = 500.0f * CloudDrift::units_per_metre;
    static constexpr float cloud_size = 220.0f * CloudDrift::units_per_metre;
    static constexpr float cloud_glow = 0.05f;
    static constexpr int cloud_octaves = 4;

private:
    /// The angle (degrees) between two ways' headings.
    static float heading_apart(const Vec3& a, const Vec3& b);
    static float degrees(float sine);
    static float smooth_step(float a, float b, float x);
    static Vec3 linear(const Vec3& colour);
    static std::uint8_t byte(float linear_value);
};

/// The dusk skies of the mounted mods over the game's own rows
/// (docs/modding.md): the table skies, one row per map, a mod rule (no shipped
/// file: the rows are the game's own, a mod's rows replace them by map). A row
/// of a decade's first map (250) covers the decade; a row of an exact map wins.
///
///   Defaults (SunsetLook::defaults() per dusk decade) <-- tables/skies.json
///        |                                                of each mod, by "map"
///        v
///   SunsetTable::current().for_map(map) --> Level (the sky sphere, the haze)
///                                       --> LookLighting (the clouds)
class SunsetTable {
public:
    /// The game's own rows: every dusk decade takes SunsetLook::defaults().
    static data::TableFile<std::vector<data::SkyRow>> base();

    /// The table of the mounted mods (GameTables::mods()), read again when they
    /// change; a file that does not read is logged and the game's rows stay.
    static SunsetTable current();

    /// The table of `mods`' rows over base(); throws std::runtime_error for a
    /// file that does not read.
    static SunsetTable of(retroeng::VirtualFileSystem* mods);

    /// Map `map`'s look: its own row, else its decade's, else the defaults.
    SunsetLook for_map(int map) const;

    /// The look of `map` in the mounted mods (current().for_map()).
    static SunsetLook at(int map);

    /// A look as a row of map `map`.
    static data::SkyRow row_of(int map, const SunsetLook& look);

private:
    explicit SunsetTable(std::vector<data::SkyRow> rows);

    std::map<int, SunsetLook> looks_;
};

}  // namespace skynet::enhanced
