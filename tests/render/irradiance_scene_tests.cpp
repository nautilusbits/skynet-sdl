// Port of SkyNet.Game.Tests/Enhanced/IrradianceSceneTests.cs: the irradiance
// bake's input: albedo, glow, winding, the volume's box and spacing, the lamps
// and the sky per preset. The data tests need SKYNET_TEST_DATA.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/render/irradiance_volume.h"
#include "retroeng/render/srgb.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/palette.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_block.h"
#include "assets/emission_classifier.h"
#include "world/lights/emissive_lamps.h"
#include "render/enhanced/irradiance_scene.h"
#include "world/lights/lamp_spots.h"
#include "world/lights/level_lights.h"
#include "render/enhanced/look_lighting.h"
#include "world/terrain.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using retroeng::render::IrradianceVolume;
using retroeng::render::PointLight;
using retroeng::render::Vertex;
using skynet::formats::GameData;
using skynet::EmissionClassifier;
using skynet::lights::EmissiveLamps;
using skynet::lights::LampLight;
using skynet::lights::LampOverride;
using skynet::lights::LevelLights;
using skynet::lights::MapLight;
using skynet::formats::GameKind;
using skynet::formats::Palette;
using skynet::TerrainGeometry;
using skynet::baking::MapBaker;
using namespace skynet::enhanced;

constexpr int test_map = 242;

bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

bool same(const std::vector<PointLight>& a, const std::vector<PointLight>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const PointLight& x = a[i];
        const PointLight& y = b[i];
        if (x.position != y.position || x.colour != y.colour || x.range != y.range ||
            x.energy != y.energy || x.spot_direction != y.spot_direction ||
            x.spot_cos_inner != y.spot_cos_inner || x.spot_cos_outer != y.spot_cos_outer ||
            x.casts_shadow != y.casts_shadow || x.shadow_role != y.shadow_role) {
            return false;
        }
    }
    return true;
}

/// 0 black (transparent), 1 white, 2 mid grey, the rest dark.
Palette test_palette() {
    std::vector<std::uint8_t> rgb(Palette::raw_size);
    for (int i = 3; i < Palette::colors; ++i) {
        rgb[i * 3] = 20;
        rgb[i * 3 + 1] = 20;
        rgb[i * 3 + 2] = 30;
    }
    rgb[3] = rgb[4] = rgb[5] = 255;
    rgb[6] = rgb[7] = rgb[8] = 128;
    return *Palette::parse(rgb);
}

/// The installed SkyNET data, when SKYNET_TEST_DATA names it.
std::unique_ptr<GameData> skynet_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr) {
        return nullptr;
    }
    std::unique_ptr<GameData> data = GameData::open(dir);
    return data && data->game() == GameKind::SkyNet ? std::move(data) : nullptr;
}

void albedo_is_the_mean_linear_colour_of_the_opaque_texels() {
    // White and mid grey; the transparent texels (0) count for nothing.
    const Palette palette = test_palette();
    const std::uint8_t pixels[] = {1, 2, 0, 0};
    const Vec3 albedo = IrradianceScene::albedo(pixels, 4, palette);

    const float expected =
        (1.0f + retroeng::render::srgb::to_linear(128 / 255.0f)) / 2.0f;
    CHECK(near(expected, albedo.x, 1e-5f));
    CHECK(near(albedo.x, albedo.z, 1e-6f));
    const std::uint8_t clear[] = {0, 0};
    CHECK(IrradianceScene::albedo(clear, 2, palette) == Vec3{});
}

void only_lamp_art_glows() {
    const Palette palette = test_palette();
    const std::vector<bool> table = EmissionClassifier::lit_table(palette);
    const std::vector<std::uint8_t> wall(100, 3);
    std::vector<std::uint8_t> strip = wall;
    strip[0] = strip[1] = 1;

    CHECK(IrradianceScene::emission(wall.data(), wall.size(), palette, table) == Vec3{});
    // Two white texels of 100: a glow of 2 % white.
    CHECK(near(0.02f * IrradianceScene::emission_gain,
               IrradianceScene::emission(strip.data(), strip.size(), palette, table).x,
               1e-5f));
}

void triangles_face_their_drawn_side() {
    const std::uint32_t up = Vertex::pack_normal(Vec3::unit_y());
    // Wound so cross(b - a, c - a) points down, but drawn facing up: turned
    // over.
    const std::vector<Vertex> quad{
        Vertex(Vec3{0, 0, 0}, {}, Vertex::white, up),
        Vertex(Vec3{1, 0, 0}, {}, Vertex::white, up),
        Vertex(Vec3{0, 0, 1}, {}, Vertex::white, up)};
    const std::vector<std::uint32_t> indices{0, 1, 2};

    const std::optional<BakeTriangles> mesh = IrradianceScene::mesh(quad, indices, nullptr);
    CHECK(mesh.has_value());
    if (mesh) {
        const std::vector<Vec3>& p = mesh->positions;
        const std::vector<int>& i = mesh->indices;
        const Vec3 n = retroeng::cross(p[i[1]] - p[i[0]], p[i[2]] - p[i[0]]);
        CHECK(n.y > 0.0f);
    }
    CHECK(!IrradianceScene::mesh(quad, indices, [](const Vec3&) { return false; }));
}

void spacing_keeps_the_probes_within_budget() {
    // A small room: the closest spacing.
    CHECK(IrradianceScene::spacing_for(Vec3{}, Vec3{500, 200, 500}) ==
          IrradianceScene::min_spacing);

    // A big outdoor area: wider, a multiple of the step, within the budget and
    // the axis cap.
    const Vec3 max{40000, 3000, 20000};
    const float spacing = IrradianceScene::spacing_for(Vec3{}, max).value_or(0.0f);
    const ProbeGrid g = IrradianceScene::probes_of(max, spacing);
    const long long count = static_cast<long long>(g.x) * g.y * g.z;
    CHECK(std::fmod(spacing, IrradianceScene::spacing_step) == 0.0f);
    CHECK((count >= 1 && count <= IrradianceScene::probe_budget));
    const int widest = std::max(g.x, std::max(g.y, g.z));
    CHECK((widest >= 2 && widest <= IrradianceVolume::max_probes_per_axis));
}

void a_box_no_map_spans_gets_no_spacing() {
    // A crafted vertex: not a number, endless, or far past any map.
    const float nan = std::nanf("");
    const float endless = std::numeric_limits<float>::infinity();
    CHECK(!IrradianceScene::spacing_for(Vec3{}, Vec3{nan, 100, 100}));
    CHECK(!IrradianceScene::spacing_for(Vec3{-endless, 0, 0}, Vec3{100, 100, 100}));
    CHECK(!IrradianceScene::spacing_for(Vec3{}, Vec3{1e30f, 1e30f, 1e30f}));
}

void outdoor_volume_holds_the_ground_around_the_built_area() {
    TerrainGeometry ground;
    ground.vertices = {Vertex(Vec3{0, -300, 0}, {}), Vertex(Vec3{100, 800, 100}, {}),
                       Vertex(Vec3{99999, -5000, 0}, {})};
    ground.indices = {0, 1, 2};

    const auto [min, max] =
        IrradianceScene::outdoor(Vec3{0, 0, 0}, Vec3{100, 200, 100}, &ground);

    CHECK(min.x == -IrradianceScene::outdoor_margin);
    CHECK(max.z == 100 + IrradianceScene::outdoor_margin);
    // The ground in the footprint reaches the box; the far vertex (outside
    // it) does not.
    CHECK(min.y == -300.0f);
    CHECK(max.y == 800.0f + IrradianceScene::outdoor_headroom);
}

void interiors_have_no_sun_nights_the_moon() {
    const Vec3 hundred{100, 100, 100};
    const auto interior = IrradianceScene::settings_for(LightPreset::Interior, Vec3{},
                                                        hundred, 48.0f, std::nullopt);
    const auto night = IrradianceScene::settings_for(LightPreset::Night, Vec3{}, hundred,
                                                     48.0f, std::nullopt);

    CHECK(interior.sun == Vec3{});
    CHECK((interior.sky.x > 0.0f && interior.sky.x < LookLighting::indoor_ambient().x));
    CHECK(night.sun_direction == LookLighting::moon_light_direction());
    CHECK(night.sun == LookLighting::moon_light() * LookLighting::moon_mood);
}

/// The bake stores the light as the frame lights it, unscaled: the frame's
/// ambient (irradiance_scale) scales the bounce.
void the_bake_is_unscaled() {
    const auto interior = IrradianceScene::settings_for(
        LightPreset::Interior, Vec3{}, Vec3{100, 100, 100}, 48.0f, std::nullopt);
    CHECK(interior.sky ==
          LookLighting::indoor_ambient() *
              (LookLighting::interior_ambient_mood * IrradianceScene::interior_sky_share));
}

void the_bakes_lamps_are_the_frames_lamps() {
    const std::unique_ptr<GameData> data = skynet_data();
    if (!data) {
        return;
    }
    const std::optional<skynet::formats::MapFile> map = data->load_map(test_map);
    const std::optional<skynet::baking::MapBlock> block =
        MapBaker::bake(*data, test_map);
    CHECK((map && block));
    if (!map || !block) {
        return;
    }
    const std::optional<IrradianceInput> input =
        IrradianceScene::build(*data, *block, *map, test_map);
    CHECK(input.has_value());

    // The frame's lamps (EnhancedEffects::collect) at their steady energies.
    std::vector<PointLight> frame;
    LevelLights(LevelLights::map_lights_of(*map, data.get(), test_map), block->lamps,
                test_map)
        .append_steady(frame);
    CHECK((input && same(frame, input->lamps)));
}

void bake_sees_fires_at_their_mean_flicker() {
    LampLight art;
    art.colour = EmissiveLamps::colour();
    art.range = 900.0f;
    art.energy = 15.0f;
    LampLight fire;
    fire.position = Vec3::one();
    fire.colour = EmissiveLamps::fire_colour();
    fire.range = 900.0f;
    fire.energy = 30.0f;
    fire.flicker = true;
    fire.phase = 1.0f;
    MapLight off;
    off.offset = 7;
    off.position = Vec3::one();
    off.colour = Vec3::one();
    off.range = 800.0f;
    off.energy = 5.0f;
    off.intensity_word = 40;
    off.starts_on = false;
    const std::vector<LampOverride> none;
    const LevelLights lights({off}, {art, fire}, -1, &none);
    std::vector<PointLight> steady;

    lights.append_steady(steady);

    // The light that starts off is left out; the art lamp as is; the fire at
    // its mean.
    CHECK_EQ(std::size_t(2), steady.size());
    if (steady.size() == 2) {
        CHECK(steady[0].energy == 15.0f);
        CHECK(near(30.0f * EmissiveLamps::mean_flicker, steady[1].energy, 1e-4f));
    }
}

void an_interior_map_bakes_from_its_block() {
    const std::unique_ptr<GameData> data = skynet_data();
    if (!data) {
        return;
    }
    const std::optional<skynet::formats::MapFile> map = data->load_map(test_map);
    const std::optional<skynet::baking::MapBlock> block =
        MapBaker::bake(*data, test_map);
    if (!map || !block) {
        CHECK(false);
        return;
    }

    const std::optional<IrradianceInput> input =
        IrradianceScene::build(*data, *block, *map, test_map);
    CHECK(input.has_value());
    if (!input) {
        return;
    }

    CHECK(input->preset == LightPreset::Interior);
    CHECK((input->triangles > 100 && !input->lamps.empty()));
    for (const auto& m : input->meshes) {
        CHECK((m.albedo.x >= 0.0f && m.albedo.x <= 1.0f));
    }
    // The volume holds the map's meshes: every lamp is inside it.
    const Vec3& lo = input->settings.min;
    const Vec3& hi = input->settings.max;
    for (const PointLight& l : input->lamps) {
        CHECK(retroeng::min(retroeng::max(l.position, lo), hi) == l.position);
    }
    const ProbeGrid g = IrradianceScene::probes_of(hi - lo, input->settings.spacing);
    const long long count = static_cast<long long>(g.x) * g.y * g.z;
    CHECK((count >= 8 && count <= IrradianceScene::probe_budget));
}

}  // namespace

TEST_SUITE("irradiance_scene") {

TEST_CASE("irradiance_scene: albedo is the mean linear colour of the opaque texels") {
    albedo_is_the_mean_linear_colour_of_the_opaque_texels();
}

TEST_CASE("irradiance_scene: only lamp art glows") {
    only_lamp_art_glows();
}

TEST_CASE("irradiance_scene: triangles face their drawn side") {
    triangles_face_their_drawn_side();
}

TEST_CASE("irradiance_scene: spacing keeps the probes within budget") {
    spacing_keeps_the_probes_within_budget();
}

TEST_CASE("irradiance_scene: a box no map spans gets no spacing") {
    a_box_no_map_spans_gets_no_spacing();
}

TEST_CASE("irradiance_scene: outdoor volume holds the ground around the built area") {
    outdoor_volume_holds_the_ground_around_the_built_area();
}

TEST_CASE("irradiance_scene: interiors have no sun nights the moon") {
    interiors_have_no_sun_nights_the_moon();
}

TEST_CASE("irradiance_scene: the bake is unscaled") {
    the_bake_is_unscaled();
}

TEST_CASE("irradiance_scene: the bakes lamps are the frames lamps") {
    the_bakes_lamps_are_the_frames_lamps();
}

TEST_CASE("irradiance_scene: bake sees fires at their mean flicker") {
    bake_sees_fires_at_their_mean_flicker();
}

TEST_CASE("irradiance_scene: an interior map bakes from its block") {
    an_interior_map_bakes_from_its_block();
}

}  // TEST_SUITE

}  // namespace skynet_tests
