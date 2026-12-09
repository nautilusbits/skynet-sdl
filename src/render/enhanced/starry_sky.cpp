#include "render/enhanced/starry_sky.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/render/srgb.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"
#include "render/enhanced/atmosphere.h"

namespace skynet::enhanced {

namespace srgb = retroeng::render::srgb;

namespace {

constexpr float pi = 3.14159265358979323846f;
constexpr float tau = 2.0f * pi;
/// The Milky Way's half width (degrees).
constexpr float band_width = 7.0f;

/// A float as the table writes it: 0.035, not 0.03500000014901161.
double rounded(float value) {
    return std::round(static_cast<double>(value) * 1e4) / 1e4;
}

data::TableFile<std::vector<data::NightSkyRow>> night_rows(
    retroeng::VirtualFileSystem* mods) {
    return data::GameTables::layer(data::table_names::night_skies,
                                   data::table_schemas::night_skies(),
                                   NightSkyTable::base(), mods);
}

}  // namespace

const Vec3& StarrySky::band_pole() {
    static const Vec3 pole = Vec3{0.35f, 0.42f, 0.84f}.normalized();
    return pole;
}

const Vec3& StarrySky::halo_colour() {
    static const Vec3 colour{0.55f, 0.6f, 0.72f};
    return colour;
}

const Vec3& StarrySky::moon_tint() {
    static const Vec3 tint{0.9f, 0.88f, 0.84f};
    return tint;
}

const Vec3& StarrySky::face_light() {
    static const Vec3 light = Vec3{-0.45f, 0.5f, 0.75f}.normalized();
    return light;
}

const Vec3& StarrySky::moon_underlight() {
    static const Vec3 light{0.006f, 0.007f, 0.009f};
    return light;
}

NightLook NightLook::defaults() { return NightLook{}; }

std::vector<NightStar> StarrySky::stars(
    const NightLook& look, const std::vector<std::pair<Vec3, Vec3>>& dos) {
    std::vector<NightStar> stars;
    stars.reserve(dos.size() + static_cast<std::size_t>(faint_stars));
    for (std::size_t i = 0; i < dos.size(); ++i) {
        const Vec3 h = Atmosphere::hash3(static_cast<int>(i), 71);
        const float bright = 0.55f + 0.9f * std::pow(h.x, 3.0f);
        stars.push_back(NightStar{
            dos[i].first, dos[i].second * (bright * look.star_brightness),
            1.6f + 1.6f * std::pow(h.x, 3.0f)});
    }

    const int count = static_cast<int>(static_cast<float>(faint_stars) *
                                       look.stars);
    for (int i = 0; i < count; ++i) {
        const Vec3 h = Atmosphere::hash3(i, 72);
        const Vec3 g = Atmosphere::hash3(i, 73);
        const Vec3 way = static_cast<float>(i) <
                                 static_cast<float>(count) * band_share
                             ? in_band(h, g.z)
                             : on_sphere(h.x, h.y);
        if (way.y < 0.0f) {
            continue;
        }

        // Many faint, a few bright: brightness by a steep power of a hash.
        const float b = 0.07f + 0.55f * std::pow(g.x, 7.0f);
        stars.push_back(NightStar{way,
                                  temperature(g.y) *
                                      (b * look.star_brightness),
                                  1.1f + 1.4f * std::pow(g.x, 6.0f)});
    }

    return stars;
}

StarrySky::StarMesh StarrySky::star_mesh(const std::vector<NightStar>& stars,
                                         float distance, float pixel) {
    StarMesh out;
    out.vertices.resize(stars.size() * static_cast<std::size_t>(star_rim + 1));
    out.indices.resize(stars.size() * static_cast<std::size_t>(star_rim) * 3);

    std::size_t v = 0;
    std::size_t n = 0;
    for (const NightStar& s : stars) {
        const Vec3 u = retroeng::cross(
                           std::abs(s.way.y) < 0.99f ? Vec3::unit_y()
                                                     : Vec3::unit_x(),
                           s.way)
                           .normalized();
        const Vec3 w = retroeng::cross(s.way, u);
        const Vec3 c = s.way * distance;
        const float r = pixel * s.pixels;
        const auto centre = static_cast<std::uint16_t>(v);
        out.vertices[v++] = retroeng::render::Vertex{
            c, retroeng::Vec2::zero(),
            packed(s.colour * fade(s.way.y), 1.0f)};
        for (int k = 0; k < star_rim; ++k) {
            const float a =
                static_cast<float>(k) * tau / static_cast<float>(star_rim);
            out.vertices[v++] = retroeng::render::Vertex{
                c + (u * std::cos(a) + w * std::sin(a)) * r,
                retroeng::Vec2::zero(), packed(Vec3::zero(), 0.0f)};
            out.indices[n++] = centre;
            out.indices[n++] =
                static_cast<std::uint16_t>(centre + 1 + k);
            out.indices[n++] = static_cast<std::uint16_t>(
                centre + 1 + (k + 1) % star_rim);
        }
    }

    return out;
}

StarrySky::BandMesh StarrySky::band_mesh(const NightLook& look,
                                         float distance) {
    const auto [u, w] = basis(band_pole());
    BandMesh out;
    out.vertices.resize(static_cast<std::size_t>(band_segments) *
                        static_cast<std::size_t>(band_rows));
    for (int s = 0; s < band_segments; ++s) {
        const float a =
            static_cast<float>(s) * tau / static_cast<float>(band_segments);
        const Vec3 along = u * std::cos(a) + w * std::sin(a);
        for (int r = 0; r < band_rows; ++r) {
            const float off =
                (static_cast<float>(r) /
                     static_cast<float>(band_rows - 1) * 2.0f -
                 1.0f) *
                band_width * 2.2f;
            const float e = off * pi / 180.0f;
            const Vec3 way = along * std::cos(e) + band_pole() * std::sin(e);
            const float across = off / band_width;
            const float mottle =
                0.45f +
                0.55f * noise(static_cast<float>(s) * 0.11f,
                              static_cast<float>(r) * 0.7f) *
                    (0.6f + 0.4f * noise(static_cast<float>(s) * 0.37f + 17.0f,
                                         static_cast<float>(r) * 1.3f));
            const float light = band_light * look.milky_way *
                                std::exp(-across * across) * mottle *
                                fade(way.y);
            out.vertices[static_cast<std::size_t>(s * band_rows + r)] =
                retroeng::render::Vertex{
                    way * distance, retroeng::Vec2::zero(),
                    packed(Vec3{0.85f, 0.9f, 1.0f} * light, 1.0f)};
        }
    }

    out.indices.reserve(static_cast<std::size_t>(band_segments) *
                        static_cast<std::size_t>(band_rows - 1) * 6);
    for (int s = 0; s < band_segments; ++s) {
        const int t = (s + 1) % band_segments;
        for (int r = 0; r < band_rows - 1; ++r) {
            const auto a = static_cast<std::uint16_t>(s * band_rows + r);
            const auto b = static_cast<std::uint16_t>(t * band_rows + r);
            out.indices.push_back(a);
            out.indices.push_back(b);
            out.indices.push_back(static_cast<std::uint16_t>(b + 1));
            out.indices.push_back(a);
            out.indices.push_back(static_cast<std::uint16_t>(b + 1));
            out.indices.push_back(static_cast<std::uint16_t>(a + 1));
        }
    }
    return out;
}

std::optional<retroeng::render::CloudLayer> StarrySky::clouds_of(
    const NightLook& look, const Vec3& moon) {
    if (look.cover <= 0.0f) {
        return std::nullopt;
    }

    const Vec3 level{moon.x, 0.0f, moon.z};
    retroeng::render::CloudLayer layer;
    layer.coverage = look.cover;
    layer.colour = linear(look.clouds);
    layer.height = cloud_height;
    layer.scale = cloud_size;
    layer.underlight = moon_underlight();
    layer.underlight_way =
        level.length_squared() > 1e-12f ? level.normalized() : Vec3::zero();
    layer.octaves = cloud_octaves;
    return layer;
}

MoonMesh StarrySky::moon_mesh(const NightLook& look,
                              const std::vector<std::uint8_t>* albedo,
                              int side) {
    const int rings = moon_rings + halo_rings;
    MoonMesh out;
    out.places.resize(static_cast<std::size_t>(1 + rings * moon_segments));
    out.colours.resize(out.places.size());
    out.places[0] = Vec2::zero();
    out.colours[0] = moon_colour(albedo, side, Vec2::zero());
    for (int r = 1; r <= rings; ++r) {
        // The disc's rings even out to its rim, the halo's spread out past it.
        const float radius =
            r <= moon_rings
                ? static_cast<float>(r) / static_cast<float>(moon_rings)
                : 1.0f + (halo_reach - 1.0f) *
                             std::pow(static_cast<float>(r - moon_rings) /
                                          static_cast<float>(halo_rings),
                                      1.5f);
        for (int s = 0; s < moon_segments; ++s) {
            const float a = static_cast<float>(s) * tau /
                            static_cast<float>(moon_segments);
            const Vec2 p = Vec2{std::cos(a), std::sin(a)} * radius;
            const std::size_t i = static_cast<std::size_t>(
                1 + (r - 1) * moon_segments + s);
            out.places[i] = p;
            out.colours[i] = r < moon_rings ? moon_colour(albedo, side, p)
                                            : halo(look, radius);
        }
    }

    out.indices.reserve(static_cast<std::size_t>(moon_segments) * 6 *
                        static_cast<std::size_t>(rings));
    for (int s = 0; s < moon_segments; ++s) {
        const int t = (s + 1) % moon_segments;
        out.indices.push_back(0);
        out.indices.push_back(static_cast<std::uint16_t>(1 + s));
        out.indices.push_back(static_cast<std::uint16_t>(1 + t));
        for (int r = 1; r < rings; ++r) {
            const auto a = static_cast<std::uint16_t>(
                1 + (r - 1) * moon_segments + s);
            const auto b = static_cast<std::uint16_t>(
                1 + (r - 1) * moon_segments + t);
            out.indices.push_back(a);
            out.indices.push_back(
                static_cast<std::uint16_t>(a + moon_segments));
            out.indices.push_back(
                static_cast<std::uint16_t>(b + moon_segments));
            out.indices.push_back(a);
            out.indices.push_back(
                static_cast<std::uint16_t>(b + moon_segments));
            out.indices.push_back(b);
        }
    }
    return out;
}

Vec3 StarrySky::moon_light(const std::vector<std::uint8_t>* albedo, int side,
                           const Vec2& p) {
    const float z = std::sqrt(std::max(0.0f, 1.0f - p.length_squared()));
    const float grey =
        albedo == nullptr ? 0.5f
                          : sample(*albedo, side, p) / 255.0f;
    const float a = albedo_lift + albedo_gain * srgb::to_linear(grey);
    const Vec3 normal{p.x, p.y, z};
    const float face =
        1.0f - face_shade +
        face_shade * std::max(0.0f, retroeng::dot(normal, face_light()));
    const float limb = 0.55f + 0.45f * std::pow(z, 0.6f);
    return moon_tint() * (a * face * limb);
}

float StarrySky::fade(float y) {
    return std::clamp(y / horizon_fade, 0.0f, 1.0f);
}

Vec3 StarrySky::temperature(float t) {
    if (t < 0.5f) {
        return retroeng::lerp(Vec3{0.7f, 0.8f, 1.0f}, Vec3::one(), t * 2.0f);
    }
    return retroeng::lerp(Vec3::one(), Vec3{1.0f, 0.82f, 0.6f},
                          (t - 0.5f) * 2.0f);
}

Vec3 StarrySky::in_band(const Vec3& hash, float spread) {
    const auto [u, w] = basis(band_pole());
    const float a = hash.x * tau;
    const float off = (hash.y + hash.z + spread - 1.5f) * band_width * 1.4f *
                      pi / 180.0f;
    return ((u * std::cos(a) + w * std::sin(a)) * std::cos(off) +
            band_pole() * std::sin(off))
        .normalized();
}

Vec3 StarrySky::on_sphere(float a, float b) {
    const float y = a * 2.0f - 1.0f;
    const float r = std::sqrt(1.0f - y * y);
    const float phi = b * tau;
    return Vec3{r * std::cos(phi), y, r * std::sin(phi)};
}

std::pair<Vec3, Vec3> StarrySky::basis(const Vec3& pole) {
    const Vec3 u = retroeng::cross(
                       std::abs(pole.y) < 0.99f ? Vec3::unit_y()
                                                : Vec3::unit_x(),
                       pole)
                       .normalized();
    return {u, retroeng::cross(pole, u)};
}

float StarrySky::noise(float x, float y) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    const auto h = [](int i, int j) {
        return Atmosphere::hash3(i * 7919 + j * 104729, 74).x;
    };
    return (h(ix, iy) * (1.0f - fx) + h(ix + 1, iy) * fx) * (1.0f - fy) +
           (h(ix, iy + 1) * (1.0f - fx) + h(ix + 1, iy + 1) * fx) * fy;
}

std::uint32_t StarrySky::packed(const Vec3& linear_colour, float alpha) {
    return retroeng::render::Vertex::rgba(
        byte(linear_colour.x), byte(linear_colour.y), byte(linear_colour.z),
        static_cast<std::uint8_t>(
            std::round(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)));
}

std::uint8_t StarrySky::byte(float linear_value) {
    return static_cast<std::uint8_t>(
        std::round(srgb::from_linear_value(std::clamp(linear_value, 0.0f,
                                                      1.0f)) *
                   255.0f));
}

Vec3 StarrySky::linear(const Vec3& colour) {
    return Vec3{srgb::to_linear(colour.x), srgb::to_linear(colour.y),
                srgb::to_linear(colour.z)};
}

std::uint32_t StarrySky::moon_colour(
    const std::vector<std::uint8_t>* albedo, int side, const Vec2& p) {
    return packed(moon_light(albedo, side, p), 1.0f);
}

std::uint32_t StarrySky::halo(const NightLook& look, float radius) {
    const float t = std::clamp((radius - 1.0f) / (halo_reach - 1.0f), 0.0f,
                               1.0f);
    // Drawn added: the halo's light is its colour times its strength.
    const float alpha =
        halo_alpha * look.moon_glow * std::pow(1.0f - t, 2.2f);
    return packed(halo_colour() * std::clamp(alpha, 0.0f, 1.0f), 1.0f);
}

float StarrySky::sample(const std::vector<std::uint8_t>& albedo, int side,
                        const Vec2& p) {
    const float x = (p.x + 1.0f) * 0.5f * static_cast<float>(side) - 0.5f;
    const float y = (1.0f - p.y) * 0.5f * static_cast<float>(side) - 0.5f;
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const auto at = [&albedo, side](int i, int j) {
        return static_cast<float>(
            albedo[static_cast<std::size_t>(
                std::clamp(j, 0, side - 1) * side + std::clamp(i, 0, side - 1))]);
    };
    return (at(x0, y0) * (1.0f - fx) + at(x0 + 1, y0) * fx) * (1.0f - fy) +
           (at(x0, y0 + 1) * (1.0f - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
}

// ---- NightSkyTable --------------------------------------------------------

const std::array<int, 4>& NightSkyTable::night_maps() {
    static const std::array<int, 4> maps{210, 220, 230, 240};
    return maps;
}

NightSkyTable::NightSkyTable(std::vector<data::NightSkyRow> rows) {
    for (const data::NightSkyRow& row : rows) {
        NightLook look;
        look.stars = static_cast<float>(row.stars);
        look.star_brightness = static_cast<float>(row.star_brightness);
        look.milky_way = static_cast<float>(row.milky_way);
        look.cover = static_cast<float>(row.cover);
        look.clouds = Vec3{static_cast<float>(row.cloud_r),
                           static_cast<float>(row.cloud_g),
                           static_cast<float>(row.cloud_b)};
        look.moon_glow = static_cast<float>(row.moon_glow);
        looks_[row.map] = look;
    }
}

data::TableFile<std::vector<data::NightSkyRow>> NightSkyTable::base() {
    data::TableFile<std::vector<data::NightSkyRow>> file;
    file.table = data::table_names::night_skies;
    file.source = "mod rule";
    file.tool = "NightSkyTable";
    for (int map : night_maps()) {
        file.rows.push_back(row_of(map, NightLook::defaults()));
    }
    return file;
}

NightSkyTable NightSkyTable::of(retroeng::VirtualFileSystem* mods) {
    if (mods == nullptr) {
        return NightSkyTable(base().rows);
    }
    return NightSkyTable(night_rows(mods).rows);
}

NightSkyTable NightSkyTable::current() {
    static std::mutex gate;
    static std::shared_ptr<retroeng::VirtualFileSystem> from;
    static std::optional<NightSkyTable> value;
    static bool loaded = false;

    const std::shared_ptr<retroeng::VirtualFileSystem> mods =
        data::GameTables::mods();
    const std::lock_guard lock(gate);
    if (!loaded || mods != from) {
        try {
            value = of(mods.get());
        } catch (const std::exception& e) {
            retroeng::Log::warn(
                "Mods", std::string(data::table_names::night_skies) + ".json: " +
                            e.what() + "; the game's rows stay");
            value = of(nullptr);
        }
        from = mods;
        loaded = true;
    }
    return *value;
}

NightLook NightSkyTable::for_map(int map) const {
    const auto own = looks_.find(map);
    if (own != looks_.end()) {
        return own->second;
    }
    const auto decade = looks_.find(map / 10 * 10);
    if (decade != looks_.end()) {
        return decade->second;
    }
    return NightLook::defaults();
}

NightLook NightSkyTable::at(int map) { return current().for_map(map); }

data::NightSkyRow NightSkyTable::row_of(int map, const NightLook& look) {
    data::NightSkyRow row;
    row.map = map;
    row.stars = rounded(look.stars);
    row.star_brightness = rounded(look.star_brightness);
    row.milky_way = rounded(look.milky_way);
    row.cover = rounded(look.cover);
    row.cloud_r = rounded(look.clouds.x);
    row.cloud_g = rounded(look.clouds.y);
    row.cloud_b = rounded(look.clouds.z);
    row.moon_glow = rounded(look.moon_glow);
    return row;
}

}  // namespace skynet::enhanced
