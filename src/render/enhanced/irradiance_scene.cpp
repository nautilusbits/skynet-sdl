// Port of SkyNet.Game/Enhanced/IrradianceScene.cs (see the header).

#include "render/enhanced/irradiance_scene.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <tuple>

#include "retroeng/render/irradiance_volume.h"
#include "retroeng/render/srgb.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "formats/texture_bank.h"
#include "world/baking/map_block.h"
#include "assets/emission_classifier.h"
#include "world/lights/level_lights.h"
#include "world/terrain.h"
#include "assets/texture_store.h"

namespace skynet::enhanced {

namespace {

using retroeng::render::BakeMesh;
using retroeng::render::IrradianceBakeSettings;
using retroeng::render::IrradianceVolume;
using retroeng::render::Vertex;

constexpr const char* dome_archive = "MDMDOBJS.BSA";
constexpr const char* dome_model = "SKY_SKY.3D";
/// The widest box a volume spans (units): far past any map (~40 000).
constexpr float max_extent = 1 << 20;

Vec3 linear(const formats::Palette& palette, int index) {
    using retroeng::render::srgb::to_linear;
    return {to_linear(palette.r(index) / 255.0f),
            to_linear(palette.g(index) / 255.0f),
            to_linear(palette.b(index) / 255.0f)};
}

/// A bucket's albedo and emission: its record's, or its flat palette colour
/// (no glow).
std::pair<Vec3, Vec3> surface_of(const baking::BlockKey& key,
                                 TextureStore& textures,
                                 const formats::Palette& palette,
                                 const std::vector<bool>& lit_table) {
    if (!key.texture) {
        return {linear(palette, key.flat), Vec3{}};
    }

    const formats::TextureRecord* record =
        textures.record(key.texture->bank, key.texture->record);
    if (record == nullptr) {
        return {Vec3{}, Vec3{}};
    }

    const std::vector<std::uint8_t>& pixels = record->pixels;
    return {IrradianceScene::albedo(pixels.data(), pixels.size(), palette),
            IrradianceScene::emission(pixels.data(), pixels.size(), palette,
                                      lit_table)};
}

/// The terrain inside the volume's footprint, each triangle its tile's mean
/// colour.
std::optional<BakeMesh> ground_of(const TerrainGeometry& ground,
                                  TextureStore& textures,
                                  const formats::Palette& palette,
                                  const Vec3& min, const Vec3& max) {
    const auto inside = [&min, &max](const Vec3& p) {
        return p.x >= min.x && p.x <= max.x && p.z >= min.z && p.z <= max.z;
    };
    std::optional<BakeTriangles> kept =
        IrradianceScene::mesh(ground.vertices, ground.indices, inside);
    if (!kept) {
        return std::nullopt;
    }

    // A triangle's tile from its atlas slot (8 x 8 slots of layout.slot
    // texels).
    const formats::TextureBank* bank = textures.bank(Terrain::tile_bank);
    const AtlasLayout layout = Terrain::layout(bank);
    const int columns = layout.side / layout.slot;
    std::vector<Vec3> tiles(layout.sizes.size());
    for (std::size_t t = 0; t < tiles.size(); ++t) {
        if (bank == nullptr || t >= bank->records().size() ||
            bank->records()[t].is_empty()) {
            continue;
        }
        const std::vector<std::uint8_t>& pixels = bank->records()[t].pixels;
        tiles[t] = IrradianceScene::albedo(pixels.data(), pixels.size(), palette);
    }

    const std::vector<int>& indices = kept->indices;
    std::vector<Vec3> albedo(indices.size() / 3);
    for (std::size_t t = 0; t < albedo.size(); ++t) {
        const retroeng::Vec2 uv =
            (ground.vertices[indices[t * 3]].uv +
             ground.vertices[indices[t * 3 + 1]].uv +
             ground.vertices[indices[t * 3 + 2]].uv) /
            3.0f;
        const int col = std::clamp(static_cast<int>(uv.x * columns), 0, columns - 1);
        const int row = std::clamp(static_cast<int>(uv.y * columns), 0, columns - 1);
        const std::size_t slot = std::min<std::size_t>(
            static_cast<std::size_t>(row * columns + col), tiles.size() - 1);
        albedo[t] = tiles.empty() ? Vec3{} : tiles[slot];
    }

    BakeMesh mesh;
    mesh.positions = std::move(kept->positions);
    mesh.indices = kept->indices;
    mesh.triangle_albedo = std::move(albedo);
    return mesh;
}

/// The dusk sun's way as the level finds it on its dome (Level's dusk sun).
std::optional<Vec3> dusk_sun(const formats::GameData& data,
                             TextureStore& textures,
                             const formats::Palette& palette) {
    if (!data.exists(dome_archive)) {
        return std::nullopt;
    }

    std::unique_ptr<formats::BsaArchive> objects = data.open_archive(dome_archive);
    const std::optional<std::vector<std::uint8_t>> bytes =
        objects ? objects->read(dome_model) : std::nullopt;
    if (!bytes || bytes->empty()) {
        return std::nullopt;
    }

    const std::optional<formats::Model3D> dome =
        formats::Model3D::parse(formats::ByteSpan{*bytes});
    if (!dome) {
        return std::nullopt;
    }
    return LookLighting::dusk_sun_direction(
        *dome,
        [&textures](int bank, int record) {
            return textures.record(bank, record);
        },
        palette);
}

}  // namespace

std::optional<IrradianceInput> IrradianceScene::build(
    const formats::GameData& data, const baking::MapBlock& block,
    const formats::MapFile& map, int number) {
    const std::optional<formats::Palette> palette = data.load_palette();
    if (!palette) {
        throw std::runtime_error("No game palette in the data folder.");
    }

    TextureStore textures(nullptr, data);
    const std::vector<bool> lit_table = EmissionClassifier::lit_table(*palette);
    const LightPreset preset = LookLighting::preset_of(number, map.is_outdoor());

    // The volume: the placed meshes' box, outdoors with ground and air round
    // it.
    std::vector<Vec3> points;
    for (const baking::BlockBucket& bucket : block.world) {
        for (const Vertex& v : bucket.vertices) {
            points.push_back(v.position);
        }
    }
    const std::optional<std::pair<Vec3, Vec3>> placed = box(points);
    if (!placed) {
        return std::nullopt;
    }

    auto [min, max] = *placed;
    const TerrainGeometry* terrain = block.terrain ? &*block.terrain : nullptr;
    if (map.is_outdoor()) {
        std::tie(min, max) = outdoor(min, max, terrain);
    }

    // A box no map spans (a crafted vertex): no bake.
    const std::optional<float> spacing = spacing_for(min, max);
    if (!spacing) {
        return std::nullopt;
    }

    IrradianceInput input;
    input.map = number;
    input.preset = preset;
    for (const baking::BlockBucket& bucket : block.world) {
        const auto [albedo, glow] =
            surface_of(bucket.key, textures, *palette, lit_table);
        std::optional<BakeTriangles> kept =
            mesh(bucket.vertices, bucket.indices, nullptr);
        if (!kept) {
            continue;
        }
        BakeMesh baked;
        baked.positions = std::move(kept->positions);
        baked.indices = std::move(kept->indices);
        baked.albedo = albedo;
        baked.emission = glow;
        input.triangles += static_cast<int>(baked.indices.size() / 3);
        input.meshes.push_back(std::move(baked));
    }

    if (map.is_outdoor() && terrain != nullptr) {
        if (std::optional<BakeMesh> ground =
                ground_of(*terrain, textures, *palette, min, max)) {
            input.triangles += static_cast<int>(ground->indices.size() / 3);
            input.meshes.push_back(std::move(*ground));
        }
    }

    // The frame's lamps as they light it: the bake is unscaled, the frame
    // scales the bounce (LookLighting::bounce_of, Lighting::irradiance_scale).
    const lights::LevelLights lights(lights::LevelLights::map_lights_of(map, &data, number),
                             block.lamps, number);
    lights.append_steady(input.lamps);

    const std::optional<Vec3> sun = preset == LightPreset::Dusk
                                        ? dusk_sun(data, textures, *palette)
                                        : std::nullopt;
    input.settings = settings_for(preset, min, max, *spacing, sun);
    return input;
}

IrradianceBakeSettings IrradianceScene::settings_for(
    LightPreset preset, const Vec3& min, const Vec3& max, float spacing,
    std::optional<Vec3> dusk_sun) {
    IrradianceBakeSettings settings;
    settings.min = min;
    settings.max = max;
    settings.spacing = spacing;
    switch (preset) {
    case LightPreset::Night:
        settings.sun_direction = LookLighting::moon_light_direction();
        settings.sun = LookLighting::moon_light() * LookLighting::moon_mood;
        settings.sky = LookLighting::night_sky() * LookLighting::night_ambient_mood;
        break;
    case LightPreset::Dusk:
        settings.sun_direction =
            dusk_sun.value_or(LookLighting::moon_light_direction());
        settings.sun =
            LookLighting::dusk_sun_light() * LookLighting::dusk_sun_mood;
        settings.sky = LookLighting::dusk_sky() * LookLighting::dusk_ambient_mood;
        break;
    case LightPreset::Interior:
        settings.sky = LookLighting::indoor_ambient() *
                       (LookLighting::interior_ambient_mood * interior_sky_share);
        break;
    }
    settings.rays = rays;
    settings.bounces = bounces;
    settings.max_degree_of_parallelism = -1;
    return settings;
}

std::optional<float> IrradianceScene::spacing_for(const Vec3& min,
                                                  const Vec3& max) {
    // A crafted vertex (NaN, endless, far out): no volume, never a cast of
    // NaN or an endless widening.
    const Vec3 size = max - min;
    const auto spans = [](float extent) {
        return std::isfinite(extent) && extent <= max_extent;
    };
    if (!spans(size.x) || !spans(size.y) || !spans(size.z)) {
        return std::nullopt;
    }

    const Vec3 kept = retroeng::max(size, Vec3{});
    float spacing = std::max(
        min_spacing,
        std::ceil(std::cbrt(kept.x * kept.y * kept.z / probe_budget) /
                  spacing_step) *
            spacing_step);

    // At max_extent apart, two probes an axis fit: the loop ends by then.
    for (; spacing <= max_extent + spacing_step; spacing += spacing_step) {
        const ProbeGrid g = probes_of(kept, spacing);
        const long long count = static_cast<long long>(g.x) * g.y * g.z;
        if (count <= probe_budget &&
            std::max(g.x, std::max(g.y, g.z)) <=
                IrradianceVolume::max_probes_per_axis) {
            return spacing;
        }
    }
    return std::nullopt;
}

ProbeGrid IrradianceScene::probes_of(const Vec3& size, float spacing) {
    const auto axis = [spacing](float extent) {
        return std::max(IrradianceVolume::min_probes_per_axis,
                        static_cast<int>(std::ceil(extent / spacing)) + 1);
    };
    return {axis(size.x), axis(size.y), axis(size.z)};
}

Vec3 IrradianceScene::albedo(const std::uint8_t* pixels, std::size_t count,
                             const formats::Palette& palette) {
    Vec3 sum;
    int opaque = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (pixels[i] == 0) {
            continue;
        }
        sum += linear(palette, pixels[i]);
        opaque++;
    }
    return opaque == 0 ? Vec3{} : sum / static_cast<float>(opaque);
}

Vec3 IrradianceScene::emission(const std::uint8_t* pixels, std::size_t count,
                               const formats::Palette& palette,
                               const std::vector<bool>& lit_table) {
    const EmissionResult r = EmissionClassifier::classify(
        formats::ByteSpan{pixels, count}, palette, lit_table);
    if (!r.emissive) {
        return Vec3{};
    }

    using retroeng::render::srgb::to_linear;
    const Vec3& c = r.mean_lit_colour;
    return Vec3{to_linear(c.x), to_linear(c.y), to_linear(c.z)} *
           (r.lit_fraction * emission_gain);
}

std::optional<BakeTriangles> IrradianceScene::mesh(
    const std::vector<Vertex>& vertices, const std::vector<std::uint32_t>& indices,
    const std::function<bool(const Vec3&)>& keep) {
    BakeTriangles out;
    out.positions.reserve(vertices.size());
    for (const Vertex& v : vertices) {
        out.positions.push_back(v.position);
    }

    out.indices.reserve(indices.size());
    for (std::size_t t = 0; t + 2 < indices.size(); t += 3) {
        const int a = static_cast<int>(indices[t]);
        const int b = static_cast<int>(indices[t + 1]);
        const int c = static_cast<int>(indices[t + 2]);
        const Vec3& pa = out.positions[a];
        const Vec3& pb = out.positions[b];
        const Vec3& pc = out.positions[c];
        if (keep && !keep((pa + pb + pc) / 3.0f)) {
            continue;
        }

        // Turned over when the winding faces away from the drawn side.
        const Vec3 normal = Vertex::unpack_normal(vertices[a].normal) +
                            Vertex::unpack_normal(vertices[b].normal) +
                            Vertex::unpack_normal(vertices[c].normal);
        const bool flip = retroeng::dot(retroeng::cross(pb - pa, pc - pa), normal) < 0.0f;
        out.indices.push_back(a);
        out.indices.push_back(flip ? c : b);
        out.indices.push_back(flip ? b : c);
    }

    if (out.indices.empty()) {
        return std::nullopt;
    }
    return out;
}

std::pair<Vec3, Vec3> IrradianceScene::outdoor(const Vec3& min, const Vec3& max,
                                               const TerrainGeometry* ground) {
    Vec3 lo{min.x - outdoor_margin, min.y, min.z - outdoor_margin};
    Vec3 hi{max.x + outdoor_margin, max.y, max.z + outdoor_margin};
    if (ground != nullptr) {
        for (const Vertex& v : ground->vertices) {
            const Vec3& p = v.position;
            if (p.x < lo.x || p.x > hi.x || p.z < lo.z || p.z > hi.z) {
                continue;
            }
            lo.y = std::min(lo.y, p.y);
            hi.y = std::max(hi.y, p.y);
        }
    }

    hi.y += outdoor_headroom;
    return {lo, hi};
}

std::optional<std::pair<Vec3, Vec3>> IrradianceScene::box(
    const std::vector<Vec3>& points) {
    if (points.empty()) {
        return std::nullopt;
    }

    constexpr float big = std::numeric_limits<float>::max();
    Vec3 min{big, big, big};
    Vec3 max{-big, -big, -big};
    for (const Vec3& p : points) {
        min = retroeng::min(min, p);
        max = retroeng::max(max, p);
    }
    return std::make_pair(min, max);
}

}  // namespace skynet::enhanced
