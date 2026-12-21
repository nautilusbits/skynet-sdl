#pragma once

// Port of SkyNet.Game/Enhanced/{StarrySky,NightSkyTable}.cs: a night map's sky
// in the enhanced look, round the DOS one (black fill, the DOS stars, the moon
// where DOS has it).
//
//   stars:     the DOS 256 (their palette tints) + many faint hashed ones, soft
//              dots of 1-3 px, a few bright; more crowd the Milky Way; none
//              under the horizon
//   milky way: a faint band (a strip of the sky sphere) along a tilted great
//              circle, mottled
//   clouds:    the engine's deck, thin and dark, lit faintly on the moon's side
//              (it hides the stars)
//   moon:      (drawn added over the black) a disc of the LRO near side shaded
//              as a ball (limb darkening, light from the DOS moon light's side),
//              a soft halo round it
//
// The table "night_skies": one row per map, a mod rule (no shipped file: the
// game's own rows are the campaign's night decades 210-240 with
// NightLook::defaults()). A row of a decade's first map covers the decade; a
// row of an exact map wins.

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <utility>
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

using retroeng::Vec2;
using retroeng::Vec3;

/// A night map's sky in the enhanced look: how many stars (a multiple of the
/// default count), how bright, the Milky Way's strength, the night clouds'
/// cover and colour (sRGB 0-1), the moon's halo.
struct NightLook {
    float stars = 1.0f;
    float star_brightness = 1.0f;
    float milky_way = 1.0f;
    float cover = 0.22f;
    Vec3 clouds{0.02f, 0.022f, 0.03f};
    float moon_glow = 1.0f;

    /// The DOS night kept: a black sky, a few thin dark clouds.
    static NightLook defaults();

    bool operator==(const NightLook& other) const {
        return stars == other.stars &&
               star_brightness == other.star_brightness &&
               milky_way == other.milky_way && cover == other.cover &&
               clouds == other.clouds && moon_glow == other.moon_glow;
    }
    bool operator!=(const NightLook& other) const { return !(*this == other); }
};

/// A star of the enhanced night: its way, its linear colour, its size (pixels
/// across).
struct NightStar {
    Vec3 way;
    Vec3 colour;
    float pixels = 1.0f;
};

/// The moon's quad in its own plane: each corner's place (x right, y up, 1 the
/// disc's radius) and its place on StarrySky::moon_image (v down).
struct MoonMesh {
    std::vector<Vec2> places;
    std::vector<Vec2> uvs;
    std::vector<std::uint16_t> indices;
};

class StarrySky {
public:
    /// The faint stars added to the DOS ones at NightLook::stars 1.
    static constexpr int faint_stars = 2200;
    /// The share of the faint stars crowded into the Milky Way.
    static constexpr float band_share = 0.35f;
    /// The band's strip: segments along it and rows across it, its brightness.
    static constexpr int band_segments = 64;
    static constexpr int band_rows = 13;
    static constexpr float band_light = 0.014f;
    /// The stars and the band fade in over the horizon up to this (sine of the
    /// elevation).
    static constexpr float horizon_fade = 0.12f;
    /// A star: one quad over the soft dot (star_dot_image, star_dot_side
    /// texels square).
    static constexpr int star_corners = 4;
    static constexpr int star_dot_side = 32;
    /// The moon: one quad over moon_image (moon_image_side texels square, the
    /// disc ~244 of them; ~280 px on screen at 3440 x 1440), the halo out to
    /// halo_reach radii.
    static constexpr int moon_image_side = 512;
    static constexpr float halo_reach = 2.1f;
    /// The halo's strength at the rim and its colour (linear).
    static constexpr float halo_alpha = 0.2f;
    /// The moon's colour at full albedo (linear) and its albedo's lift (the
    /// maria not black).
    static constexpr float albedo_lift = 0.12f;
    static constexpr float albedo_gain = 1.9f;
    /// The way the moon's light falls on its face (screen: up-left, as the DOS
    /// art), and how much.
    static constexpr float face_shade = 0.35f;
    /// The deck's height and cell (units), octaves and the moon's light under
    /// it (linear).
    static constexpr float cloud_height = 600.0f * CloudDrift::units_per_metre;
    static constexpr float cloud_size = 260.0f * CloudDrift::units_per_metre;
    static constexpr int cloud_octaves = 4;

    /// The Milky Way's pole (its great circle lies across it).
    static const Vec3& band_pole();
    static const Vec3& halo_colour();
    static const Vec3& moon_tint();
    static const Vec3& face_light();
    static const Vec3& moon_underlight();

    /// The night's stars: `dos` (ways, linear tints) brighter and larger, then
    /// the faint hashed ones, under the horizon none.
    static std::vector<NightStar> stars(
        const NightLook& look,
        const std::vector<std::pair<Vec3, Vec3>>& dos);

    /// The stars as soft dots `pixel` units across a pixel at the sky's
    /// distance: a quad each over star_dot_image, tinted by the star's colour
    /// (drawn added).
    struct StarMesh {
        std::vector<retroeng::render::Vertex> vertices;
        std::vector<std::uint16_t> indices;
    };
    static StarMesh star_mesh(const std::vector<NightStar>& stars,
                              float distance, float pixel);

    /// The soft dot (sRGB RGBA, star_dot_side square): bright at the centre,
    /// falling to black at the quad's inscribed circle.
    static std::vector<std::uint8_t> star_dot_image();

    /// The Milky Way: a strip band_rows rows across its great circle, its light
    /// falling off across it and mottled along it (drawn added), dark under the
    /// horizon.
    struct BandMesh {
        std::vector<retroeng::render::Vertex> vertices;
        std::vector<std::uint16_t> indices;
    };
    static BandMesh band_mesh(const NightLook& look, float distance);

    /// The thin night deck, lit a little from under on the moon's side;
    /// nullopt without cover.
    static std::optional<retroeng::render::CloudLayer> clouds_of(
        const NightLook& look, const Vec3& moon);

    /// The moon's quad, halo_reach radii each way.
    static MoonMesh moon_mesh();

    /// The moon's disc and halo (sRGB RGBA, moon_image_side square, row 0 at
    /// the top): moon_light inside the disc, the halo past it, black beyond.
    /// `albedo`: the near side's grey, `side` texels square (0: an even grey).
    static std::vector<std::uint8_t> moon_image(
        const NightLook& look, const std::vector<std::uint8_t>* albedo,
        int side);

    /// The moon's linear colour at `p` on its disc (unit radius): the albedo
    /// lifted and gained, darkened to the limb, a little brighter on the lit
    /// side.
    static Vec3 moon_light(const std::vector<std::uint8_t>* albedo, int side,
                           const Vec2& p);

    /// The sky's light fading in over the horizon (by the sine of the
    /// elevation).
    static float fade(float y);

private:
    /// A star's colour by a hash: blue-white through white to warm.
    static Vec3 temperature(float t);
    /// A way in the Milky Way: along its circle, spread across it
    /// (gaussian-ish).
    static Vec3 in_band(const Vec3& hash, float spread);
    static Vec3 on_sphere(float a, float b);
    static std::pair<Vec3, Vec3> basis(const Vec3& pole);
    /// Smooth value noise in [0, 1].
    static float noise(float x, float y);
    static std::uint32_t packed(const Vec3& linear, float alpha);
    static std::uint8_t byte(float linear_value);
    static Vec3 linear(const Vec3& colour);
    /// The halo past the rim: its colour, fading out to halo_reach radii.
    static std::uint32_t halo(const NightLook& look, float radius);
    /// The near side's grey at `p` (bilinear; y up).
    static float sample(const std::vector<std::uint8_t>& albedo, int side,
                        const Vec2& p);
};

/// The night skies of the mounted mods over the game's own rows: the table
/// night_skies, one row per map, a mod rule (no shipped file: the rows are the
/// game's own, a mod's rows replace them by map). A row of a decade's first map
/// (210) covers the decade; a row of an exact map wins.
///
///   Defaults (NightLook::defaults() per night decade) <-- tables/night_skies.json
///        |                                                of each mod, by "map"
///        v
///   NightSkyTable::current().for_map(map) --> Level (stars, Milky Way, moon)
///                                         --> LookLighting (the clouds)
class NightSkyTable {
public:
    /// The campaign's night decades (missions 1-4).
    static const std::array<int, 4>& night_maps();

    /// The game's own rows: every night decade takes NightLook::defaults().
    static data::TableFile<std::vector<data::NightSkyRow>> base();

    /// The table of the mounted mods (GameTables::mods()), read again when they
    /// change; a file that does not read is logged and the game's rows stay.
    static NightSkyTable current();

    /// The table of `mods`' rows over base(); throws std::runtime_error for a
    /// file that does not read.
    static NightSkyTable of(retroeng::VirtualFileSystem* mods);

    /// Map `map`'s look: its own row, else its decade's, else the defaults (a
    /// deathmatch arena's).
    NightLook for_map(int map) const;

    /// The look of `map` in the mounted mods (current().for_map()).
    static NightLook at(int map);

    /// A look as a row of map `map`.
    static data::NightSkyRow row_of(int map, const NightLook& look);

private:
    explicit NightSkyTable(std::vector<data::NightSkyRow> rows);

    std::map<int, NightLook> looks_;
};

}  // namespace skynet::enhanced
