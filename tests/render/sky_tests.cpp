// Port of SkyNet.Game.Tests/Enhanced/{SunsetSkyTests,StarrySkyTests}.cs: the
// enhanced sky's gradient and glow, the haze matching its horizon, its meshes,
// its clouds, the night's stars, Milky Way and moon, and the mod tables they are
// read from.

#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/mounts.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/render/srgb.h"
#include "data/table_schemas.h"
#include "render/enhanced/starry_sky.h"
#include "render/enhanced/sunset_sky.h"
#include "render/level.h"
#include "world/dusk_maps.h"

namespace skynet_tests {
namespace {

namespace data = skynet::data;

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using skynet::enhanced::NightLook;
using skynet::enhanced::NightSkyTable;
using skynet::enhanced::StarrySky;
using skynet::enhanced::SunsetLook;
using skynet::enhanced::SunsetSky;
using skynet::enhanced::SunsetTable;

constexpr float pi = 3.14159265358979323846f;

bool near3(const Vec3& a, const Vec3& b, float epsilon = 1e-3f) {
    return std::abs(a.x - b.x) < epsilon && std::abs(a.y - b.y) < epsilon &&
           std::abs(a.z - b.z) < epsilon;
}

Vec3 linear(const Vec3& c) {
    return Vec3{retroeng::render::srgb::to_linear(c.x),
                retroeng::render::srgb::to_linear(c.y),
                retroeng::render::srgb::to_linear(c.z)};
}

Vec3 way(float heading_deg, float elevation_deg) {
    const float h = heading_deg * pi / 180.0f;
    const float e = elevation_deg * pi / 180.0f;
    return Vec3{std::sin(h) * std::cos(e), std::sin(e),
                std::cos(h) * std::cos(e)};
}

float luma(const Vec3& c) {
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

/// A temp folder with a tables/skies.json or tables/night_skies.json in it.
class TablesFolder {
public:
    explicit TablesFolder(const std::string& file, const std::string& json)
        : path_(unique_temp_dir("skynet-sky")) {
        std::filesystem::create_directories(path_ / "tables");
        std::ofstream(path_ / "tables" / file) << json;
    }
    ~TablesFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    std::string path() const { return path_.string(); }

private:
    std::filesystem::path path_;
};

}  // namespace

TEST_SUITE("sky") {

TEST_CASE("sky: all") {
    const SunsetLook dusk = SunsetLook::defaults();
    const Vec3 sun = SunsetSky::sun_of(Vec3{-1.0f, -0.5f, 0.0f}, Vec3::unit_y(),
                                       dusk.sun_elevation);

    // ---- The dusk sky -------------------------------------------------------

    // The sun takes the light's heading at its own height.
    CHECK(std::abs(sun.length() - 1.0f) < 1e-3f);
    CHECK(std::abs(std::asin(sun.y) * 180.0f / pi - dusk.sun_elevation) < 0.01f);
    CHECK(sun.x > 0.99f);  // the light goes -X: the sun stands at +X
    CHECK(SunsetSky::sun_of(std::nullopt, Vec3{0.0f, -1.0f, -1.0f}, 3.0f).z >
          0.99f);

    // Away from the sun, at and under the horizon: the fog's colour (no band).
    {
        const Vec4 haze = SunsetSky::haze_of(dusk);
        const Vec3 horizon =
            linear(Vec3{haze.x, haze.y, haze.z});
        for (float e : {0.0f, -5.0f, -60.0f}) {
            CHECK(near3(horizon, SunsetSky::colour_at(dusk, way(-90.0f, e), sun),
                        1e-3f));
        }
    }

    // The sky darkens up to the zenith.
    {
        const auto luma_at = [&dusk, &sun](float e) {
            return luma(SunsetSky::colour_at(dusk, way(-90.0f, e), sun));
        };
        CHECK(luma_at(0.0f) > luma_at(SunsetSky::low_elevation));
        CHECK(luma_at(SunsetSky::low_elevation) > luma_at(45.0f));
        CHECK(luma_at(45.0f) > luma_at(89.0f));
    }

    // The glow is brightest at the sun and none under the horizon.
    {
        const Vec3 at_sun = SunsetSky::colour_at(dusk, sun, sun);
        const Vec3 aside = SunsetSky::colour_at(
            dusk, way(90.0f - 60.0f, dusk.sun_elevation), sun);
        const Vec3 behind = SunsetSky::colour_at(
            dusk, way(-90.0f, dusk.sun_elevation), sun);
        CHECK((at_sun.x > aside.x && aside.x > behind.x));

        const Vec4 haze = SunsetSky::haze_of(dusk);
        CHECK(near3(linear(Vec3{haze.x, haze.y, haze.z}),
                    SunsetSky::colour_at(dusk, way(90.0f, -5.0f), sun),
                    1e-3f));
    }

    // The mesh is a closed sphere round the eye.
    {
        const skynet::enhanced::SkyMesh mesh = SunsetSky::mesh(dusk, sun);
        CHECK_EQ(static_cast<std::size_t>(2 + (SunsetSky::rings - 1) *
                                                 SunsetSky::segments),
                 mesh.vertices.size());
        CHECK_EQ(static_cast<std::size_t>(SunsetSky::segments) * 6 *
                     static_cast<std::size_t>(SunsetSky::rings - 1),
                 mesh.indices.size());
        bool radii = true;
        for (const retroeng::render::Vertex& v : mesh.vertices) {
            radii = radii && std::abs(v.position.length() - SunsetSky::radius) <
                                  0.1f;
        }
        CHECK(radii);
        bool in_range = true;
        for (std::uint16_t i : mesh.indices) {
            in_range = in_range && i < mesh.vertices.size();
        }
        CHECK(in_range);
        CHECK(near3(sun * SunsetSky::radius, mesh.vertices[0].position, 1e-2f));
    }

    // The deck is lit from the sun's side; none without cover.
    {
        const std::optional<retroeng::render::CloudLayer> deck =
            SunsetSky::clouds_of(dusk, sun);
        CHECK(deck.has_value());
        if (deck) {
            CHECK(std::abs(deck->coverage - dusk.cover) < 1e-6f);
            CHECK(retroeng::dot(deck->underlight_way, Vec3::unit_x()) > 0.99f);
        }
        SunsetLook clear = dusk;
        clear.cover = 0.0f;
        CHECK(!SunsetSky::clouds_of(clear, sun).has_value());
    }

    // The table round-trips and covers the dusk decades.
    {
        const data::TableFile<std::vector<data::SkyRow>> file =
            SunsetTable::base();
        CHECK_EQ(skynet::DuskMaps::all().size(), file.rows.size());
        for (std::size_t i = 0;
             i < file.rows.size() && i < skynet::DuskMaps::all().size();
             ++i) {
            CHECK_EQ(skynet::DuskMaps::all()[i], file.rows[i].map);
        }

        // The schema writes and reads the rows back unchanged.
        const retroeng::JsonItem written =
            data::table_schemas::skies().write(file);
        const data::TableFile<std::vector<data::SkyRow>> read =
            data::table_schemas::skies().read(
                retroeng::JsonItem::parse(written.to_string().c_str()));
        CHECK(read.rows == file.rows);

        CHECK(SunsetTable::of(nullptr).for_map(253) == dusk);
    }

    // A mod row overrides a map; its decade keeps the rest.
    {
        data::SkyRow row = SunsetTable::row_of(251, [&dusk] {
            SunsetLook changed = dusk;
            changed.cover = 0.9f;
            changed.sun_elevation = 10.0f;
            return changed;
        }());
        const retroeng::JsonItem written_row =
            data::table_schemas::skies().write(
                data::TableFile<std::vector<data::SkyRow>>{"", "", "", "", "",
                                                           {row}});
        retroeng::JsonItem rows = retroeng::JsonItem::new_array();
        rows.add(*written_row.member("rows").items().at(0));
        retroeng::JsonItem file = retroeng::JsonItem::new_object();
        file.add("rows", rows);
        const TablesFolder folder("skies.json", file.to_string());

        retroeng::VirtualFileSystem vfs;
        vfs.mount(std::make_shared<retroeng::FolderMount>(folder.path()), 0,
                  "m0");
        const SunsetTable table = SunsetTable::of(&vfs);
        CHECK(std::abs(table.for_map(251).cover - 0.9f) < 1e-6f);
        CHECK(std::abs(table.for_map(251).sun_elevation - 10.0f) < 1e-6f);
        CHECK(table.for_map(250) == dusk);
    }

    // ---- The night sky ------------------------------------------------------

    const NightLook night = NightLook::defaults();

    // The DOS stars are kept and faint ones added over the horizon.
    {
        std::vector<std::pair<Vec3, Vec3>> dos = {
            {Vec3::unit_y(), Vec3::one()},
            {Vec3{1.0f, 0.2f, 0.0f}.normalized(), Vec3{1.0f, 0.9f, 0.8f}}};
        const std::vector<skynet::enhanced::NightStar> stars =
            StarrySky::stars(night, dos);
        CHECK(stars.size() > 2);
        if (stars.size() > 2) {
            CHECK(stars[0].way == dos[0].first);
            CHECK(stars[1].way == dos[1].first);
            CHECK(stars.size() > static_cast<std::size_t>(StarrySky::faint_stars / 3));
            bool over_horizon = true;
            for (const auto& s : stars) {
                over_horizon = over_horizon && s.way.y >= 0.0f && s.pixels >= 1.0f;
            }
            CHECK(over_horizon);

            // Many faint, a few bright.
            std::size_t faint = 0;
            for (std::size_t i = 2; i < stars.size(); ++i) {
                if (stars[i].colour.length() < 0.5f) {
                    ++faint;
                }
            }
            CHECK(static_cast<float>(faint) >
                  static_cast<float>(stars.size() - 2) * 0.8f);
        }

        NightLook none = night;
        none.stars = 0.0f;
        CHECK_EQ(static_cast<std::size_t>(2), StarrySky::stars(none, dos).size());
    }

    // The star mesh is a quad a star, a pixel scale across, over the soft dot.
    {
        const std::vector<skynet::enhanced::NightStar> stars =
            StarrySky::stars(night, {});
        const StarrySky::StarMesh mesh = StarrySky::star_mesh(stars, 1000.0f, 2.0f);
        CHECK_EQ(stars.size() * static_cast<std::size_t>(StarrySky::star_corners),
                 mesh.vertices.size());
        CHECK_EQ(stars.size() * 6, mesh.indices.size());
        const float side = (mesh.vertices[1].position - mesh.vertices[0].position)
                               .length();
        CHECK(std::abs(side - 2.0f * 2.0f * stars[0].pixels) < 1e-3f);
        CHECK(mesh.vertices[2].uv == Vec2{1.0f, 0.0f});

        // The dot: bright in the middle, black at the corners.
        const std::vector<std::uint8_t> dot = StarrySky::star_dot_image();
        const int n = StarrySky::star_dot_side;
        CHECK_EQ(static_cast<std::size_t>(n * n * 4), dot.size());
        CHECK(dot[static_cast<std::size_t>((n / 2) * n + n / 2) * 4] > 230);
        CHECK_EQ(0, dot[0]);
    }

    // The band is dark under the horizon.
    {
        const StarrySky::BandMesh mesh = StarrySky::band_mesh(night, 1000.0f);
        bool in_range = true;
        for (std::uint16_t i : mesh.indices) {
            in_range = in_range && i < mesh.vertices.size();
        }
        CHECK(in_range);
        bool dark_under = true;
        bool any_lit = false;
        for (const retroeng::render::Vertex& v : mesh.vertices) {
            if (v.position.y < 0.0f) {
                dark_under = dark_under && (v.colour & 0xffffffu) == 0u;
            }
            any_lit = any_lit || (v.colour & 0xffffffu) != 0u;
        }
        CHECK(dark_under);
        CHECK(any_lit);
    }

    // The moon darkens to its limb and keeps its maria.
    {
        const Vec3 centre = StarrySky::moon_light(nullptr, 0, Vec2::zero());
        const Vec3 limb = StarrySky::moon_light(nullptr, 0, Vec2{0.98f, 0.0f});
        CHECK(limb.x < centre.x);

        // A dark texel (a mare) reads darker than a bright one at the same
        // place.
        const std::vector<std::uint8_t> dark(4, 40);
        const std::vector<std::uint8_t> bright(4, 200);
        CHECK(StarrySky::moon_light(&dark, 2, Vec2::zero()).x <
              StarrySky::moon_light(&bright, 2, Vec2::zero()).x);
    }

    // The moon is one quad out to the halo's reach over its image: the disc,
    // then a fading halo, black at the edge.
    {
        const skynet::enhanced::MoonMesh mesh = StarrySky::moon_mesh();
        CHECK_EQ(static_cast<std::size_t>(4), mesh.places.size());
        CHECK_EQ(mesh.places.size(), mesh.uvs.size());
        CHECK_EQ(static_cast<std::size_t>(6), mesh.indices.size());
        CHECK(std::abs(mesh.places[2].x - StarrySky::halo_reach) < 1e-6f);

        const std::vector<std::uint8_t> image =
            StarrySky::moon_image(night, nullptr, 0);
        const int n = StarrySky::moon_image_side;
        CHECK_EQ(static_cast<std::size_t>(n * n * 4), image.size());
        const auto at = [&image, n](int x, int y) {
            return image[static_cast<std::size_t>(y * n + x) * 4];
        };
        const int rim = static_cast<int>(static_cast<float>(n) * 0.5f *
                                         (1.0f + 1.0f / StarrySky::halo_reach));
        CHECK(at(n / 2, n / 2) > at(rim + 2, n / 2));  // disc over halo
        CHECK(at(rim + 2, n / 2) > 0);                 // the halo
        CHECK_EQ(0, at(0, n / 2));                     // the halo's edge
        CHECK_EQ(0, at(0, 0));
    }

    // The night's meshes stay cheap: drawn unculled every frame (DOS's sky is
    // 514 triangles; the dense meshes were 32.8k).
    {
        std::vector<std::pair<Vec3, Vec3>> dos(256, {Vec3::unit_y(), Vec3::one()});
        const std::vector<skynet::enhanced::NightStar> stars =
            StarrySky::stars(night, dos);
        const std::size_t triangles =
            (StarrySky::star_mesh(stars, 1000.0f, 1.0f).indices.size() +
             StarrySky::band_mesh(night, 1000.0f).indices.size() +
             StarrySky::moon_mesh().indices.size()) /
            3;
        CHECK(triangles <= static_cast<std::size_t>(4500));
    }

    // The deck is lit on the moon's side; none without cover.
    {
        const Vec3 moon = skynet::Level::moon_direction();
        const std::optional<retroeng::render::CloudLayer> deck =
            StarrySky::clouds_of(night, moon);
        CHECK(deck.has_value());
        if (deck) {
            CHECK(std::abs(deck->coverage - night.cover) < 1e-6f);
            CHECK(retroeng::dot(
                      deck->underlight_way,
                      Vec3{moon.x, 0.0f, moon.z}.normalized()) > 0.99f);
        }
        NightLook clear = night;
        clear.cover = 0.0f;
        CHECK(!StarrySky::clouds_of(clear, moon).has_value());
    }

    // The night table round-trips; a mod row overrides its map.
    {
        const data::TableFile<std::vector<data::NightSkyRow>> file =
            NightSkyTable::base();
        const retroeng::JsonItem written =
            data::table_schemas::night_skies().write(file);
        const data::TableFile<std::vector<data::NightSkyRow>> read =
            data::table_schemas::night_skies().read(
                retroeng::JsonItem::parse(written.to_string().c_str()));
        CHECK(read.rows == file.rows);

        CHECK(NightSkyTable::of(nullptr).for_map(213) == night);
        CHECK(NightSkyTable::of(nullptr).for_map(605) == night);  // an arena

        data::NightSkyRow row = NightSkyTable::row_of(230, [&night] {
            NightLook changed = night;
            changed.stars = 2.0f;
            changed.cover = 0.0f;
            return changed;
        }());
        const retroeng::JsonItem written_row =
            data::table_schemas::night_skies().write(
                data::TableFile<std::vector<data::NightSkyRow>>{
                    "", "", "", "", "", {row}});
        retroeng::JsonItem rows = retroeng::JsonItem::new_array();
        rows.add(*written_row.member("rows").items().at(0));
        retroeng::JsonItem table_file = retroeng::JsonItem::new_object();
        table_file.add("rows", rows);
        const TablesFolder folder("night_skies.json", table_file.to_string());

        retroeng::VirtualFileSystem vfs;
        vfs.mount(std::make_shared<retroeng::FolderMount>(folder.path()), 0,
                  "m0");
        const NightSkyTable table = NightSkyTable::of(&vfs);
        CHECK(std::abs(table.for_map(231).stars - 2.0f) < 1e-6f);
        CHECK(std::abs(table.for_map(231).cover - 0.0f) < 1e-6f);
        CHECK(table.for_map(210) == night);
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
