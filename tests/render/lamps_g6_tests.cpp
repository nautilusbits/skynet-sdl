// Port of the C# lamp, 3D VIEW and depth tests of package G6a
// (SkyNet.Game.Tests/Enhanced/{EmissiveLampsTests,LampSpotsTests}.cs cases
// since v1.1.0, Baking/MapBlockTests.cs TheShippedLightsAreAnInput,
// Menu/StereoMenuTests.cs HUD SIZE / HUD HEIGHT, SceneDepthTests.cs): lamps
// merged per fitting, floor panels, lit bulbs and the map lights under them,
// tiled strips, hand lights and texture cuts, the 3D VIEW HUD rows and the
// near plane 4.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/lights.h"
#include "retroeng/render/point_light.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "world/baking/bake_inputs.h"
#include "world/baking/map_baker.h"
#include "assets/emission_classifier.h"
#include "world/lights/emissive_lamps.h"
#include "world/lights/lamp_spots.h"
#include "world/lights/level_lights.h"
#include "settings/menu_settings.h"
#include "ui/menu/stereo_options.h"
#include "ui/menu/stereo_screen.h"
#include "render/scene_depth.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::LensProfile;
using retroeng::render::PointLight;
using retroeng::render::light_falloff::energy_at_ref;
using skynet::formats::GameData;
using skynet::EmissionClassifier;
using skynet::lights::FireSprite;
using skynet::lights::HandLight;
using skynet::lights::LampOverride;
using skynet::lights::LampSpots;
using skynet::lights::LevelLights;
using skynet::lights::EmissiveLamps;
using skynet::lights::EmissiveMesh;
using skynet::lights::EmissiveSurface;
using skynet::lights::LampLight;
using skynet::lights::LitMask;
using skynet::lights::MapLight;
using skynet::formats::GameDataLocator;
using skynet::formats::GameKind;
using skynet::formats::MapFile;
using skynet::SceneDepth;
using skynet::settings::MenuSettings;
using skynet::settings::SettingsStore;
using skynet::menu::StereoOptions;
using skynet::menu::StereoScreen;
using namespace skynet::lights;
namespace baking = skynet::baking;

bool near(float a, float b, float tolerance = 1e-3f) {
    return std::fabs(a - b) <= tolerance;
}

std::optional<std::string> data_dir() {
    if (const char* value = std::getenv("SKYNET_TEST_DATA")) {
        return std::string(value);
    }
    return std::nullopt;
}

/// The installed SkyNET data, when SKYNET_TEST_DATA names it.
std::unique_ptr<GameData> skynet_data() {
    const std::optional<std::string> dir = data_dir();
    if (!dir) {
        return nullptr;
    }
    std::unique_ptr<GameData> data = GameData::open(*dir);
    return data && data->game() == GameKind::SkyNet ? std::move(data) : nullptr;
}

/// Future Shock beside SkyNET's data (the installer's layout), when there.
std::unique_ptr<GameData> future_shock() {
    const std::optional<std::string> dir = data_dir();
    if (!dir || !skynet_data()) {
        return nullptr;
    }
    const std::optional<std::string> fs = GameDataLocator::other_game_dir(*dir);
    return fs ? GameData::open(*fs, *dir) : nullptr;
}

/// A 16 x 16 mask lit in a 4 x 4 patch at texels 6-9.
LitMask patch_mask() {
    std::vector<bool> lit(16 * 16, false);
    for (int y = 6; y < 10; ++y) {
        for (int x = 6; x < 10; ++x) {
            lit[static_cast<std::size_t>(y * 16 + x)] = true;
        }
    }
    return LitMask(16, 16, lit, 64);
}

/// A quad at `corners`, UV 0-1 over it, one normal.
EmissiveSurface quad(const std::vector<Vec3>& corners, const Vec3& normal) {
    return EmissiveSurface{patch_mask(),
                           corners,
                           {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}},
                           {normal, normal, normal, normal},
                           {0, 1, 2, 0, 2, 3},
                           -1};
}

/// A 400 x 400 ceiling at y 300 facing down.
EmissiveMesh ceiling(const Mat4& world) {
    const float size = 400.0f;
    return EmissiveMesh{world,
                        {0.0f, 300.0f, -size},
                        {size, 300.0f, 0.0f},
                        {quad({{0.0f, 300.0f, 0.0f},
                               {size, 300.0f, 0.0f},
                               {size, 300.0f, -size},
                               {0.0f, 300.0f, -size}},
                              -Vec3::unit_y())},
                        "",
                        -1};
}

MapLight map_light(int offset, const Vec3& position, float range, float energy) {
    MapLight light;
    light.offset = offset;
    light.position = position;
    light.colour = Vec3::one();
    light.range = range;
    light.energy = energy;
    light.intensity_word = 63;
    light.starts_on = true;
    return light;
}

// ---- EmissiveLampsTests -------------------------------------------------------

/// FS MAP.129's corridor ceilings tile 479/1, a 6-texel strip at x 37-42 of
/// 64, four times across a quad: 14 samples a side fell at u = k/7 of a tile,
/// all beside the strip, and the corridor got no lamp.
void tiled_strip_gives_a_lamp() {
    std::vector<bool> lit(64 * 64, false);
    for (int y = 6; y < 58; ++y) {
        for (int x = 37; x < 43; ++x) {
            lit[static_cast<std::size_t>(y * 64 + x)] = true;
        }
    }

    const Vec3 down = -Vec3::unit_y();
    EmissiveSurface strip{LitMask(64, 64, lit, 96),
                          {{0.0f, 300.0f, 0.0f},
                           {256.0f, 300.0f, 0.0f},
                           {256.0f, 300.0f, -256.0f},
                           {0.0f, 300.0f, -256.0f}},
                          {{4.0f, 2.0f}, {4.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 2.0f}},
                          {down, down, down, down},
                          {0, 1, 2, 0, 2, 3},
                          -1};
    const EmissiveMesh mesh{Mat4::identity(),
                            {0.0f, 300.0f, -256.0f},
                            {256.0f, 300.0f, 0.0f},
                            {strip},
                            "",
                            -1};
    const std::vector<LampLight> lamps = EmissiveLamps::build({mesh});
    CHECK_EQ(std::size_t(1), lamps.size());
    if (!lamps.empty()) {
        CHECK(near(lamps[0].position.y, 300.0f - EmissiveLamps::drop));
    }
}

void copies_share_one_lamp() {
    // Two copies of a ceiling placed 100 u apart: one world cell, one lamp
    // (was one each).
    const std::vector<LampLight> lamps = EmissiveLamps::build(
        {ceiling(Mat4::identity()),
         ceiling(Mat4::create_translation(Vec3{100.0f, 0.0f, 0.0f}))});
    CHECK_EQ(std::size_t(1), lamps.size());
    if (!lamps.empty()) {
        CHECK(near(lamps[0].position.x, 250.0f, 8.0f));
    }
}

void floor_panel_lights_the_floor() {
    // A lit floor panel at y 0 facing up, its mesh 400 u tall: its lamp lights
    // the floor around it.
    const EmissiveMesh floor{Mat4::identity(),
                             {0.0f, 0.0f, -400.0f},
                             {400.0f, 400.0f, 0.0f},
                             {quad({{0.0f, 0.0f, -400.0f},
                                    {400.0f, 0.0f, -400.0f},
                                    {400.0f, 0.0f, 0.0f},
                                    {0.0f, 0.0f, 0.0f}},
                                   Vec3::unit_y())},
                             "",
                             -1};
    const std::vector<LampLight> lamps = EmissiveLamps::build({floor});
    CHECK_EQ(std::size_t(1), lamps.size());
    if (lamps.empty()) {
        return;
    }

    const LampLight& lamp = lamps[0];
    const PointLight light = LampSpots::derive(lamp, lamp.colour);
    const Vec3 at{500.0f, 0.0f, -200.0f};
    const Vec3 to = (at - light.position).normalized();
    CHECK((lamp.position.y >= 1.0f &&
           lamp.position.y <= 400.0f - EmissiveLamps::ceiling_gap));
    CHECK(retroeng::render::light_falloff::light(light.position, light.range,
                                                 light.energy, at,
                                                 Vec3::unit_y()) *
              light.cone_factor(to) >
          0.0f);
}

void lit_bulb_gives_a_steady_lamp() {
    // 204/18 (26130) a lit pendant; 204/17 (26129) the same one switched off.
    const std::vector<LampLight> lamps = EmissiveLamps::bulbs(
        {FireSprite{26130, {10.0f, 0.0f, 30.0f}, 600.0f, 3},
         FireSprite{26129, Vec3::zero(), 600.0f, 4}});
    CHECK_EQ(std::size_t(1), lamps.size());
    if (lamps.empty()) {
        return;
    }
    CHECK(!lamps[0].flicker);
    CHECK_EQ(26130, lamps[0].texture);
    CHECK((lamps[0].position.y >= 1.0f && lamps[0].position.y <= 300.0f));
    CHECK(!LampSpots::is_spot(lamps[0]));
}

/// MAP.604: the map light 3872, 400, -5180 sits 59 u under the lit pendant's
/// bulb (3870, 459, -5182) with twice its energy, so its glow lit the walls
/// under the bulb.
void map_light_under_a_bulb_hangs_at_it() {
    const std::vector<LampLight> bulbs = EmissiveLamps::bulbs(
        {FireSprite{26130, {3870.0f, 450.0f, -5182.0f}, 152.0f, 3}});
    CHECK_EQ(std::size_t(1), bulbs.size());
    if (bulbs.empty()) {
        return;
    }

    const MapLight under = map_light(17, {3872.0f, 400.0f, -5180.0f}, 2050.0f, 45.0f);
    const MapLight apart = map_light(18, {4400.0f, 400.0f, -5180.0f}, 800.0f, 45.0f);
    const std::vector<LampOverride> none;
    std::vector<PointLight> lights;
    LevelLights({under, apart}, bulbs, 604, &none).append(lights, 0.0f, nullptr);
    CHECK(lights.size() >= 2);
    if (lights.size() < 2) {
        return;
    }
    CHECK(lights[0].position == bulbs[0].position);
    CHECK(near(lights[0].energy, 45.0f));
    CHECK(lights[1].position == apart.position);
}

/// The bake's lights: the fires at their mean flicker, the steady lamps as
/// lit.
void steady_lights_take_the_mean_flicker() {
    LampLight fire;
    fire.position = Vec3{0.0f, 10.0f, 0.0f};
    fire.colour = Vec3::one();
    fire.range = 500.0f;
    fire.energy = 2.0f;
    fire.flicker = true;
    fire.phase = 1.0f;
    LampLight steady = fire;
    steady.flicker = false;

    const std::vector<LampOverride> none;
    const LevelLights lights({}, {fire, steady}, 1, &none);
    std::vector<PointLight> into;
    lights.append_steady(into);
    CHECK_EQ(std::size_t(2), into.size());
    if (into.size() == 2) {
        CHECK(near(into[0].energy, 2.0f * EmissiveLamps::mean_flicker));
        CHECK(near(into[1].energy, 2.0f));
    }
}

/// Future Shock's MAP.129 has 685 lit cells over its mesh copies: every lit
/// place keeps a lamp in its world cell (the 128 cap kept 128).
void big_map_keeps_a_lamp_every_lit_place() {
    const std::unique_ptr<GameData> data = future_shock();
    if (!data) {
        return;
    }
    const std::optional<MapFile> map = data->load_map(129);
    const std::optional<skynet::formats::Palette> palette = data->load_palette();
    CHECK((map.has_value() && palette.has_value()));
    if (!map || !palette) {
        return;
    }

    std::vector<LampLight> kept;
    for (const LampLight& l : EmissiveLamps::for_map(
             *data, *map, 129, LevelLights::art_lamp_max_fraction)) {
        if (!l.flicker) {
            kept.push_back(l);
        }
    }

    const std::vector<bool> lit_table = EmissionClassifier::lit_table(*palette);
    std::map<int, std::optional<LitMask>> masks;
    std::vector<Vec3> places;
    for (const skynet::formats::MapEntity& e : map->entities()) {
        if (e.variant() != skynet::formats::MapEntityVariant::Mesh ||
            e.name_index < 0 ||
            e.name_index >= static_cast<int>(map->names().size())) {
            continue;
        }
        const std::optional<skynet::formats::Model3D> model = data->load_model(
            map->names()[static_cast<std::size_t>(e.name_index)] + ".3D");
        if (!model) {
            continue;
        }

        const auto mask = [&](int w) -> const LitMask* {
            auto it = masks.find(w);
            if (it == masks.end()) {
                std::optional<LitMask> made;
                const std::optional<skynet::formats::TextureBank> b =
                    data->load_texture_bank(w >> 7);
                if (b && !b->records().empty()) {
                    const int last = static_cast<int>(b->records().size()) - 1;
                    const skynet::formats::TextureRecord& r = b->records()
                        [static_cast<std::size_t>(std::clamp(w & 0x7F, 0, last))];
                    if (!r.is_empty()) {
                        made = EmissiveLamps::mask_of(
                            r, *palette, lit_table, LevelLights::art_lamp_max_fraction);
                    }
                }
                it = masks.emplace(w, std::move(made)).first;
            }
            return it->second ? &*it->second : nullptr;
        };
        const std::optional<EmissiveMesh> mesh =
            EmissiveLamps::from_model(*model, EmissiveLamps::placement_of(e), mask);
        if (mesh) {
            for (const LampLight& l : EmissiveLamps::build({*mesh})) {
                places.push_back(l.position);
            }
        }
    }

    int unlit = 0;
    for (const Vec3& p : places) {
        const bool lamp = std::any_of(kept.begin(), kept.end(), [&](const LampLight& l) {
            return (l.position - p).length() < 2.0f * EmissiveLamps::cell;
        });
        unlit += lamp ? 0 : 1;
    }
    CHECK(static_cast<int>(kept.size()) < EmissiveLamps::max_lamps);
    CHECK_EQ(0, unlit);
}

/// SkyNET MAP.232's ceiling 274/12 peaks just under the cut: the shipped lamp
/// data makes it a lamp. MAP.604's lit pendants 204/18 light.
void shipped_rows_and_bulbs_light() {
    const std::unique_ptr<GameData> data = skynet_data();
    if (!data) {
        return;
    }

    const std::optional<MapFile> m232 = data->load_map(232);
    const std::optional<MapFile> m604 = data->load_map(604);
    CHECK((m232.has_value() && m604.has_value()));
    if (!m232 || !m604) {
        return;
    }
    const std::vector<LampLight> on232 = EmissiveLamps::for_map(
        *data, *m232, 232, LevelLights::art_lamp_max_fraction);
    CHECK(std::any_of(on232.begin(), on232.end(), [](const LampLight& l) {
        return l.texture == (274 << 7 | 12);
    }));
    const std::vector<LampLight> on604 = EmissiveLamps::for_map(
        *data, *m604, 604, LevelLights::art_lamp_max_fraction);
    CHECK(std::any_of(on604.begin(), on604.end(), [](const LampLight& l) {
        return l.texture == 26130 && !l.flicker;
    }));
}

/// Future Shock MAP.031's barrack ceiling carries cyan ring panels, 471/2,
/// whose brightest texels peak under the emissive cut: the shipped lamp data
/// makes them a lamp over the room (it was black under them).
void ceiling_rings_light_the_barrack() {
    const std::unique_ptr<GameData> data = future_shock();
    if (!data) {
        return;
    }
    const std::optional<MapFile> map = data->load_map(31);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const Vec3 feet{11040.0f, -63.0f, -11616.0f};
    const LampLight* ring = nullptr;
    const std::vector<LampLight> lamps =
        EmissiveLamps::for_map(*data, *map, 31, LevelLights::art_lamp_max_fraction);
    for (const LampLight& l : lamps) {
        if (l.texture != (471 << 7 | 2)) {
            continue;
        }
        if (ring == nullptr ||
            (l.position - feet).length() < (ring->position - feet).length()) {
            ring = &l;
        }
    }
    CHECK(ring != nullptr);
    if (ring == nullptr) {
        return;
    }
    CHECK(ring->position.y > feet.y);
    const Vec2 across{ring->position.x - feet.x, ring->position.z - feet.z};
    CHECK(across.length() <= ring->range);
}

// ---- LampSpotsTests -----------------------------------------------------------

void hand_lights_land_on_their_map_only() {
    const std::string json = R"({ "lamps": [ { "model": "LAMP" } ],
        "lights": [ { "map": 191, "position": [100, 200, -300], "colour": [1, 0, 0], "intensity": 0.2, "range": 700 },
                    { "map": 192, "position": [0, 50, 0] } ] })";
    CHECK_EQ(std::size_t(1), LampSpots::parse(json).size());
    const std::vector<HandLight> rows = LampSpots::lights(json);

    // MAP.191's row is a steady omni of its own colour, intensity and range;
    // none on MAP.193.
    const std::vector<LampLight> on191 = EmissiveLamps::hand(rows, 191);
    CHECK_EQ(std::size_t(1), on191.size());
    CHECK(EmissiveLamps::hand(rows, 193).empty());
    if (on191.size() == 1) {
        CHECK((on191[0].position == Vec3{100.0f, 200.0f, -300.0f}));
        const std::vector<LampOverride> none;
        std::vector<PointLight> all;
        LevelLights({}, on191, 191, &none).append(all, 0.0f, nullptr);
        CHECK_EQ(std::size_t(1), all.size());
        if (all.size() == 1) {
            CHECK(!all[0].is_spot());
            CHECK((all[0].colour == Vec3{1.0f, 0.0f, 0.0f}));
            CHECK(near(all[0].energy, energy_at_ref(0.2f), 1e-4f));
            CHECK(near(all[0].range, 700.0f));
        }
    }

    // Left out: the art lamps' white at 0.10, range 900.
    const std::vector<LampLight> on192 = EmissiveLamps::hand(rows, 192);
    CHECK_EQ(std::size_t(1), on192.size());
    if (on192.size() == 1) {
        CHECK(on192[0].colour == EmissiveLamps::colour());
        CHECK(near(on192[0].energy, energy_at_ref(EmissiveLamps::intensity_at_ref),
                   1e-4f));
        CHECK(near(on192[0].range, 900.0f));
    }
}

void bad_lights_are_refused() {
    CHECK_THROWS(LampSpots::parse(R"({ "glows": [] })"));
    CHECK(LampSpots::parse(R"({ "lights": [] })").empty());
    CHECK_THROWS(LampSpots::lights(R"({ "lights": [ { "position": [0, 0, 0] } ] })"));
    CHECK_THROWS(LampSpots::lights(R"({ "lights": [ { "map": 191 } ] })"));
    CHECK_THROWS(
        LampSpots::lights(R"({ "lights": [ { "map": 191, "position": [0, 0] } ] })"));
    CHECK_THROWS(LampSpots::lights(
        R"({ "lights": [ { "map": 191, "position": [0, 0, 0], "cone": 30 } ] })"));

    // A row's texture cut.
    const std::vector<LampOverride> cut =
        LampSpots::parse(R"({ "lamps": [ { "texture": "274/12", "cut": 0.7 } ] })");
    CHECK((cut.size() == 1 && cut[0].cut && near(*cut[0].cut, 0.7f)));
}

/// The shipped hand lights light the dark rooms the art leaves.
void shipped_hand_lights() {
    CHECK(!EmissiveLamps::hand(LampSpots::shipped_lights(GameKind::FutureShock), 191)
               .empty());
    CHECK(EmissiveLamps::hand(LampSpots::shipped_lights(GameKind::FutureShock), 199)
              .empty());
    CHECK(!EmissiveLamps::hand(LampSpots::shipped_lights(GameKind::SkyNet), 286)
               .empty());
    CHECK(LampSpots::shipped(GameKind::None).empty());

    // A map's bake input: its hand lights and the cuts that reach it.
    const std::string rows = LampSpots::shipped_rows_of(GameKind::FutureShock, 583);
    CHECK(rows.find("light 1824,105,-2304 - - -\n") != std::string::npos);
    CHECK(rows.find("cut " + std::to_string(383 << 7 | 11) + " 0.55\n") !=
          std::string::npos);
    CHECK(LampSpots::shipped_rows_of(GameKind::FutureShock, 192).find(
              "<1, 0.25, 0.2>") != std::string::npos);
}

/// Future Shock MAP.583's garage has no lit art: its ceiling fittings carry
/// hand lights over the car hiding the armour.
void gas_station_garage_is_lit() {
    const Vec3 car{1801.0f, 43.0f, -2228.0f};
    const std::vector<LampLight> lamps =
        EmissiveLamps::hand(LampSpots::shipped_lights(GameKind::FutureShock), 583);
    CHECK(std::any_of(lamps.begin(), lamps.end(), [&](const LampLight& l) {
        return l.position.y > car.y && (l.position - car).length() < l.range / 3.0f;
    }));
}

/// The hanging bulb 204/9 is drawn lit in both games: SkyNET's MAP.341 lights
/// at its bulbs as Future Shock's does.
void hanging_bulb_lights_in_skynet() {
    const std::unique_ptr<GameData> data = skynet_data();
    if (!data) {
        return;
    }
    const int bulb = 204 << 7 | 9;
    const std::optional<MapFile> map = data->load_map(341);
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    const std::vector<LampLight> lamps = EmissiveLamps::for_map(*data, *map, 341);
    CHECK(std::any_of(lamps.begin(), lamps.end(), [&](const LampLight& l) {
        return l.texture == bulb && !l.flicker;
    }));
}

// ---- MapBlockTests ------------------------------------------------------------

/// A map's shipped hand lights and texture cuts are baked into its lamps: they
/// are an input of its block, so a changed row bakes the map again.
void shipped_lights_are_an_input() {
    const std::unique_ptr<GameData> data = skynet_data();
    if (!data) {
        return;
    }

    // MAP.229 has hand lights, MAP.210 none.
    for (const int n : {229, 210}) {
        const std::optional<baking::MapBlock> block = baking::MapBaker::bake(*data, n);
        CHECK(block.has_value());
        if (!block) {
            continue;
        }
        const std::string name = baking::BakeInputs::lights_of(n);
        CHECK(std::any_of(block->inputs.begin(), block->inputs.end(),
                          [&](const baking::BlockInput& i) { return i.name == name; }));
    }

    baking::BakeInputs inputs(*data, baking::BakeTables::current());
    CHECK(inputs.md5_of(baking::BakeInputs::lights_of(229)) !=
          inputs.md5_of(baking::BakeInputs::lights_of(210)));
}

// ---- StereoMenuTests ----------------------------------------------------------

void hud_size_and_height() {
    // The rows: HUD SIZE and HUD HEIGHT after VIEWER.
    CHECK((StereoScreen::rows[5].id == "hudsize" && StereoScreen::rows[5].label == "HUD SIZE"));
    CHECK((StereoScreen::rows[6].id == "hudlift" && StereoScreen::rows[6].label == "HUD HEIGHT"));

    // A step from the defaults, as the menu's: 60 -> 70 %, 15 -> 20 %.
    MenuSettings s;
    CHECK_EQ(70, StereoOptions::step_hud_size(s.hud_size, 1));
    CHECK_EQ(20, StereoOptions::step_hud_lift(s.hud_lift, 1));
    CHECK_EQ(40, StereoOptions::step_hud_size(80, 1));  // wraps
    CHECK_EQ(30, StereoOptions::step_hud_lift(0, -1));
    CHECK_EQ(40, StereoOptions::step_hud_size(52, -1));

    // Saved and read back; the lens carries them.
    s.stereo = "sbsfull";
    s.viewer = "custom";
    s.lens_k1 = 25;
    s.lens_k2 = 61;
    s.hud_size = 50;
    s.hud_lift = 10;
    const std::filesystem::path dir = unique_temp_dir("skynet_lamps_g6_stereo");
    const std::string path = (dir / "round.json").string();
    SettingsStore::save(s, path);
    MenuSettings back = SettingsStore::load(path);
    CHECK_EQ(SettingsStore::text(s), SettingsStore::text(back));
    CHECK_EQ(50, back.hud_size);
    CHECK_EQ(10, back.hud_lift);
    const LensProfile lens = back.lens();
    CHECK((near(lens.k1, 0.25f) && near(lens.k2, 0.61f)));
    CHECK((near(lens.canvas_scale, 0.5f) && near(lens.canvas_lift, 0.1f)));

    // A file from before V7 keeps the defaults; bad values fall back.
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        CHECK(f != nullptr);
        if (f != nullptr) {
            const std::string old =
                R"({"format": "skynet-csharp-settings", "version": 1, "viewer": "oculus", "hudSize": 5, "hudLift": 90})";
            std::fwrite(old.data(), 1, old.size(), f);
            std::fclose(f);
        }
    }
    back = SettingsStore::load(path);
    const LensProfile generic = back.lens();
    CHECK(near(generic.k1, LensProfile::generic().k1));
    CHECK(near(generic.canvas_scale, MenuSettings::default_hud_size / 100.0f));
    CHECK(near(generic.canvas_lift, MenuSettings::default_hud_lift / 100.0f));
    std::error_code error;
    std::filesystem::remove_all(dir, error);
}

// ---- SceneDepthTests ----------------------------------------------------------

/// A point's depth after the float32 transform, as the GPU computes it:
/// fused multiply-adds. Unfused, clip z and w round apart (C# ebd3e20: 118 of
/// 2000 leaves through the wall at 3992 on a CPU without FMA).
float depth_of(const Mat4& vp, const Vec3& p) {
    const float* m = vp.m;  // row-major: M13 = m[2], M43 = m[14]
    const float z = std::fma(m[10], p.z, std::fma(m[6], p.y, m[2] * p.x)) + m[14];
    const float w = std::fma(m[11], p.z, std::fma(m[7], p.y, m[3] * p.x)) + m[15];
    return z / w;
}

/// MAP.210's gate (#72): BIGDOOR's leaves stand 10 units behind the wall's
/// front face (6 behind its back) where they slide behind it, some 50 000
/// units from the origin: the original look's standard depth keeps them
/// behind out to the high detail's far distance (3992).
void leaf_behind_wall_stays_behind() {
    constexpr float fov_y = 1.2f;
    constexpr float aspect = 16.0f / 9.0f;
    const Vec3 wall{49455.0f, 737.0f, -55818.0f};

    // The leaves put in front of the wall over 2000 views (a fixed seed; C#'s
    // Random(72) is not reproducible here).
    const auto wrong_at = [&](float near_plane, float gap, float distance) {
        const Mat4 projection = Mat4::create_perspective_field_of_view(
            fov_y, aspect, near_plane, SceneDepth::far_plane);
        std::mt19937 random(72);
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        int wrong = 0;
        for (int i = 0; i < 2000; ++i) {
            // The eye strafes across the approach, looking at the gate.
            const Vec3 eye{49250.0f + unit(random) * 400.0f, 1160.0f,
                           wall.z + distance};
            const Mat4 view_projection =
                Mat4::create_look_at(eye, eye + Vec3{0.1f, -0.1f, -1.0f},
                                     Vec3::unit_y()) *
                projection;
            const Vec3 front =
                wall + Vec3{unit(random) * 200.0f, unit(random) * 250.0f, 0.0f};
            if (depth_of(view_projection, front - Vec3{0.0f, 0.0f, gap}) <=
                depth_of(view_projection, front)) {
                ++wrong;
            }
        }
        return wrong;
    };

    CHECK_EQ(0, wrong_at(SceneDepth::near_plane, 6.0f, 2000.0f));
    CHECK_EQ(0, wrong_at(SceneDepth::near_plane, 10.0f, 3992.0f));
    // At the far distance a 6-unit gap is the error's edge: near 4 keeps far
    // fewer leaves in front than near 1 (C#'s seed happened to find none).
    const int at_4 = wrong_at(SceneDepth::near_plane, 6.0f, 3992.0f);
    const int at_1 = wrong_at(1.0f, 6.0f, 3992.0f);
    std::fprintf(stderr, "leaf gap 6 at 3992: near 4 %d, near 1 %d wrong\n", at_4, at_1);
    CHECK(at_4 * 4 <= at_1);
    CHECK(wrong_at(1.0f, 6.0f, 2000.0f) > 0);
}

}  // namespace

TEST_SUITE("lamps_g6") {

TEST_CASE("lamps_g6: tiled strip gives a lamp") {
    tiled_strip_gives_a_lamp();
}

TEST_CASE("lamps_g6: copies share one lamp") {
    copies_share_one_lamp();
}

TEST_CASE("lamps_g6: floor panel lights the floor") {
    floor_panel_lights_the_floor();
}

TEST_CASE("lamps_g6: lit bulb gives a steady lamp") {
    lit_bulb_gives_a_steady_lamp();
}

TEST_CASE("lamps_g6: map light under a bulb hangs at it") {
    map_light_under_a_bulb_hangs_at_it();
}

TEST_CASE("lamps_g6: steady lights take the mean flicker") {
    steady_lights_take_the_mean_flicker();
}

TEST_CASE("lamps_g6: big map keeps a lamp every lit place") {
    big_map_keeps_a_lamp_every_lit_place();
}

TEST_CASE("lamps_g6: shipped rows and bulbs light") {
    shipped_rows_and_bulbs_light();
}

TEST_CASE("lamps_g6: ceiling rings light the barrack") {
    ceiling_rings_light_the_barrack();
}

TEST_CASE("lamps_g6: hand lights land on their map only") {
    hand_lights_land_on_their_map_only();
}

TEST_CASE("lamps_g6: bad lights are refused") {
    bad_lights_are_refused();
}

TEST_CASE("lamps_g6: shipped hand lights") {
    shipped_hand_lights();
}

TEST_CASE("lamps_g6: gas station garage is lit") {
    gas_station_garage_is_lit();
}

TEST_CASE("lamps_g6: hanging bulb lights in skynet") {
    hanging_bulb_lights_in_skynet();
}

TEST_CASE("lamps_g6: shipped lights are an input") {
    shipped_lights_are_an_input();
}

TEST_CASE("lamps_g6: hud size and height") {
    hud_size_and_height();
}

TEST_CASE("lamps_g6: leaf behind wall stays behind") {
    leaf_behind_wall_stays_behind();
}

}  // TEST_SUITE

}  // namespace skynet_tests
