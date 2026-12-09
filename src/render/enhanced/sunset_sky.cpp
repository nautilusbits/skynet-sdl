#include "render/enhanced/sunset_sky.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <mutex>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/render/srgb.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"
#include "render/level.h"
#include "world/dusk_maps.h"

namespace skynet::enhanced {

namespace srgb = retroeng::render::srgb;

namespace {

constexpr float pi = 3.14159265358979323846f;
constexpr float tau = 2.0f * pi;

/// A float as the table writes it: 0.44, not 0.4399999976158142.
double rounded(float value) {
    return std::round(static_cast<double>(value) * 1e4) / 1e4;
}

data::TableFile<std::vector<data::SkyRow>> sunset_rows(
    retroeng::VirtualFileSystem* mods) {
    return data::GameTables::layer(data::table_names::skies,
                                   data::table_schemas::skies(),
                                   SunsetTable::base(), mods);
}

}  // namespace

SunsetLook SunsetLook::defaults() {
    SunsetLook look;
    look.horizon = Vec3{0.44f, 0.1f, 0.06f};
    look.low = Vec3{0.36f, 0.05f, 0.035f};
    look.zenith = Vec3{0.09f, 0.018f, 0.03f};
    look.glow = Vec3{1.0f, 0.52f, 0.2f};
    look.sun_elevation = 3.0f;
    look.glow_width = 38.0f;
    look.cover = 0.3f;
    look.clouds = Vec3{0.06f, 0.02f, 0.02f};
    return look;
}

Vec3 SunsetSky::sun_of(const std::optional<Vec3>& light, const Vec3& fallback,
                       float elevation) {
    const Vec3 to = -(light ? *light : fallback);
    const retroeng::Vec2 flat{to.x, to.z};
    const retroeng::Vec2 heading =
        flat.length_squared() > 1e-12f ? flat / flat.length()
                                       : retroeng::Vec2::unit_x();
    const float e = elevation * pi / 180.0f;
    return Vec3{heading.x * std::cos(e), std::sin(e), heading.y * std::cos(e)};
}

Vec3 SunsetSky::colour_at(const SunsetLook& look, const Vec3& way,
                          const Vec3& sun) {
    const float e = degrees(way.y);
    const Vec3 horizon = linear(look.horizon);

    // The gradient: horizon -> deep red -> zenith, flat below the horizon.
    const Vec3 low =
        retroeng::lerp(horizon, linear(look.low),
                       smooth_step(0.0f, low_elevation, e));
    const Vec3 sky = retroeng::lerp(
        low, linear(look.zenith),
        std::pow(smooth_step(low_elevation * 0.5f, zenith_elevation, e), 0.8f));

    // The glow: a core and halo round the sun, a band along the horizon under
    // it (by heading).
    const float c = std::max(0.0f, retroeng::dot(way, sun));
    const float round = core_strength * std::pow(c, core_power) +
                        halo_strength * std::pow(c, halo_power);
    const float off = heading_apart(way, sun) / look.glow_width;
    const float band = band_strength * std::exp(-off * off) *
                       std::exp(-std::max(e, 0.0f) / band_height);
    const Vec3 glow = linear(look.glow) *
                      ((round + band) *
                       smooth_step(glow_floor, glow_full, e));
    return sky + glow;
}

SkyMesh SunsetSky::mesh(const SunsetLook& look, const Vec3& sun) {
    const Vec3 u = retroeng::cross(
                       std::abs(sun.y) < 0.99f ? Vec3::unit_y() : Vec3::unit_x(),
                       sun)
                       .normalized();
    const Vec3 v = retroeng::cross(sun, u);

    SkyMesh out;
    out.vertices.resize(static_cast<std::size_t>(2 + (rings - 1) * segments));
    const auto corner = [&look, &sun](const Vec3& way) {
        const Vec3 c = colour_at(look, way, sun);
        return retroeng::render::Vertex{
            way * radius, retroeng::Vec2::zero(),
            retroeng::render::Vertex::rgba(byte(c.x), byte(c.y), byte(c.z),
                                           255)};
    };

    out.vertices[0] = corner(sun);
    out.vertices[out.vertices.size() - 1] = corner(-sun);
    for (int r = 1; r < rings; ++r) {
        const float theta =
            pi * std::pow(static_cast<float>(r) / static_cast<float>(rings),
                          ring_crowding);
        for (int s = 0; s < segments; ++s) {
            const float phi =
                static_cast<float>(s) * tau / static_cast<float>(segments);
            const Vec3 way =
                sun * std::cos(theta) +
                (u * std::cos(phi) + v * std::sin(phi)) * std::sin(theta);
            out.vertices[static_cast<std::size_t>(1 + (r - 1) * segments + s)] =
                corner(way);
        }
    }

    // Fans at both poles, quads between the rings.
    const auto ring = [](int r, int s) {
        return static_cast<std::uint16_t>(1 + (r - 1) * segments + s);
    };
    const std::uint16_t last =
        static_cast<std::uint16_t>(out.vertices.size() - 1);
    out.indices.reserve(static_cast<std::size_t>(segments) * 6 *
                        static_cast<std::size_t>(rings - 1));
    const auto add = [&out](std::initializer_list<std::uint16_t> list) {
        out.indices.insert(out.indices.end(), list);
    };
    for (int s = 0; s < segments; ++s) {
        const int n = (s + 1) % segments;
        add({0, ring(1, s), ring(1, n)});
        add({last, ring(rings - 1, n), ring(rings - 1, s)});
        for (int r = 1; r < rings - 1; ++r) {
            add({ring(r, s), ring(r + 1, s), ring(r + 1, n),
                 ring(r, s), ring(r + 1, n), ring(r, n)});
        }
    }
    return out;
}

Vec4 SunsetSky::haze_of(const SunsetLook& look) {
    return Vec4{look.horizon.x, look.horizon.y, look.horizon.z, 1.0f};
}

std::optional<retroeng::render::CloudLayer> SunsetSky::clouds_of(
    const SunsetLook& look, const Vec3& sun) {
    if (look.cover <= 0.0f) {
        return std::nullopt;
    }

    const Vec3 level{sun.x, 0.0f, sun.z};
    retroeng::render::CloudLayer layer;
    layer.coverage = look.cover;
    layer.colour = linear(look.clouds);
    layer.height = cloud_height;
    layer.scale = cloud_size;
    layer.underlight = linear(look.glow) * cloud_glow;
    layer.underlight_way =
        level.length_squared() > 1e-12f ? level.normalized() : Vec3::zero();
    layer.octaves = cloud_octaves;
    return layer;
}

float SunsetSky::heading_apart(const Vec3& a, const Vec3& b) {
    float d = std::atan2(a.x, a.z) - std::atan2(b.x, b.z);
    d = d - tau * std::nearbyint(d / tau);
    return std::abs(d) * 180.0f / pi;
}

float SunsetSky::degrees(float sine) {
    return std::asin(std::clamp(sine, -1.0f, 1.0f)) * 180.0f / pi;
}

float SunsetSky::smooth_step(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Vec3 SunsetSky::linear(const Vec3& colour) {
    return Vec3{srgb::to_linear(colour.x), srgb::to_linear(colour.y),
                srgb::to_linear(colour.z)};
}

std::uint8_t SunsetSky::byte(float linear_value) {
    return static_cast<std::uint8_t>(
        std::round(srgb::from_linear_value(std::clamp(linear_value, 0.0f, 1.0f)) *
                   255.0f));
}

SunsetTable::SunsetTable(std::vector<data::SkyRow> rows) {
    for (const data::SkyRow& row : rows) {
        // A row of a decade's first map covers the decade.
        SunsetLook look;
        look.horizon = Vec3{static_cast<float>(row.horizon_r),
                            static_cast<float>(row.horizon_g),
                            static_cast<float>(row.horizon_b)};
        look.low = Vec3{static_cast<float>(row.low_r),
                        static_cast<float>(row.low_g),
                        static_cast<float>(row.low_b)};
        look.zenith = Vec3{static_cast<float>(row.zenith_r),
                           static_cast<float>(row.zenith_g),
                           static_cast<float>(row.zenith_b)};
        look.glow = Vec3{static_cast<float>(row.glow_r),
                         static_cast<float>(row.glow_g),
                         static_cast<float>(row.glow_b)};
        look.sun_elevation = static_cast<float>(row.sun_elevation);
        look.glow_width = static_cast<float>(row.glow_width);
        look.cover = static_cast<float>(row.cover);
        look.clouds = Vec3{static_cast<float>(row.cloud_r),
                           static_cast<float>(row.cloud_g),
                           static_cast<float>(row.cloud_b)};
        looks_[row.map] = look;
    }
}

data::TableFile<std::vector<data::SkyRow>> SunsetTable::base() {
    data::TableFile<std::vector<data::SkyRow>> file;
    file.table = data::table_names::skies;
    file.source = "mod rule";
    file.tool = "SunsetTable";
    for (int map : DuskMaps::all()) {
        file.rows.push_back(row_of(map, SunsetLook::defaults()));
    }
    return file;
}

SunsetTable SunsetTable::of(retroeng::VirtualFileSystem* mods) {
    if (mods == nullptr) {
        return SunsetTable(base().rows);
    }
    return SunsetTable(sunset_rows(mods).rows);
}

SunsetTable SunsetTable::current() {
    static std::mutex gate;
    static std::shared_ptr<retroeng::VirtualFileSystem> from;
    static std::optional<SunsetTable> value;
    static bool loaded = false;

    const std::shared_ptr<retroeng::VirtualFileSystem> mods =
        data::GameTables::mods();
    const std::lock_guard lock(gate);
    if (!loaded || mods != from) {
        try {
            value = of(mods.get());
        } catch (const std::exception& e) {
            retroeng::Log::warn("Mods", std::string(data::table_names::skies) +
                                            ".json: " + e.what() +
                                            "; the game's rows stay");
            value = of(nullptr);
        }
        from = mods;
        loaded = true;
    }
    return *value;
}

SunsetLook SunsetTable::for_map(int map) const {
    const auto own = looks_.find(map);
    if (own != looks_.end()) {
        return own->second;
    }
    const auto decade = looks_.find(map / 10 * 10);
    if (decade != looks_.end()) {
        return decade->second;
    }
    return SunsetLook::defaults();
}

SunsetLook SunsetTable::at(int map) { return current().for_map(map); }

data::SkyRow SunsetTable::row_of(int map, const SunsetLook& look) {
    data::SkyRow row;
    row.map = map;
    row.horizon_r = rounded(look.horizon.x);
    row.horizon_g = rounded(look.horizon.y);
    row.horizon_b = rounded(look.horizon.z);
    row.low_r = rounded(look.low.x);
    row.low_g = rounded(look.low.y);
    row.low_b = rounded(look.low.z);
    row.zenith_r = rounded(look.zenith.x);
    row.zenith_g = rounded(look.zenith.y);
    row.zenith_b = rounded(look.zenith.z);
    row.glow_r = rounded(look.glow.x);
    row.glow_g = rounded(look.glow.y);
    row.glow_b = rounded(look.glow.z);
    row.sun_elevation = rounded(look.sun_elevation);
    row.glow_width = rounded(look.glow_width);
    row.cover = rounded(look.cover);
    row.cloud_r = rounded(look.clouds.x);
    row.cloud_g = rounded(look.clouds.y);
    row.cloud_b = rounded(look.clouds.z);
    return row;
}

}  // namespace skynet::enhanced
