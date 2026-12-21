// Port of the C# ENHANCED look tests of package G6 (SkyNet.Game.Tests/
// Enhanced/{LookGradeTests,LookVolumetricTests,LookBounceTests,
// GroundShadowTests,StaticCastersTests}.cs): AgX, auto exposure and a cached
// grade per preset, the lit haze, the bounce's run-time scale, the ground
// casting the sun's shadow and the level's static shadow casters; and
// LookLighting's reflections from a level's probes.

#include <cmath>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "retroeng/platform/display.h"
#include "retroeng/render/colour_grade.h"
#include "retroeng/render/half_float.h"
#include "retroeng/render/irradiance_volume.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/material.h"
#include "retroeng/render/reflection_probe.h"
#include "retroeng/render/volumetric_light.h"
#include "render/enhanced/look_grade.h"
#include "render/enhanced/look_lighting.h"
#include "render/level.h"
#include "assets/level_draw.h"
#include "world/terrain.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::platform::Os;
using retroeng::render::Caster;
using retroeng::render::ColourGrade;
using retroeng::render::IrradianceVolume;
using retroeng::render::Lighting;
using retroeng::render::Material;
using retroeng::render::ReflectionQuality;
using retroeng::render::Reflections;
using retroeng::render::ShadowFilter;
using retroeng::render::ShadowQuality;
using retroeng::render::ShadowTerminator;
using retroeng::render::TextureHandle;
using retroeng::render::ToneCurve;
using retroeng::render::VolumetricQuality;
using skynet::Detail;
using skynet::LevelDraw;
using skynet::Motion;
using skynet::Sky;
using skynet::ParticleLevel;
using skynet::Terrain;
using skynet::caster_of;
using skynet::robot_shadow_reach;
using skynet::robot_shadowless;
using skynet::enhanced::LightPreset;
using skynet::enhanced::LookGrade;
using skynet::enhanced::LookLighting;

constexpr LightPreset presets[] = {LightPreset::Night, LightPreset::Dusk,
                                   LightPreset::Interior};

bool close(float a, float b, float tolerance = 1e-5f) {
    return std::fabs(a - b) <= tolerance;
}

float gap(const Vec3& a, const Vec3& b) { return (a - b).length(); }

// ---- LookGradeTests ---------------------------------------------------------

void test_presets_take_agx_auto_exposure_and_grade() {
    for (const LightPreset preset : presets) {
        const Lighting lighting =
            LookLighting::for_preset(preset, std::nullopt, 2000.0f, 1.0f);
        CHECK(lighting.tone_curve == ToneCurve::AgX);
        CHECK(lighting.auto_exposure == LookLighting::exposure_of(preset));
        CHECK(lighting.grade == LookGrade::of(preset));
    }
}

void test_brightness_still_scales_the_exposure() {
    const Lighting lighting = LookLighting::for_preset(
        LightPreset::Interior, std::nullopt, 2000.0f, 1.5f);
    CHECK(close(1.5f * LookLighting::exposure_mood, lighting.exposure));
}

void test_each_preset_keeps_one_grade() {
    CHECK(LookGrade::of(LightPreset::Night) == LookGrade::of(LightPreset::Night));
    CHECK(LookLighting::for_preset(LightPreset::Dusk, std::nullopt, 2000.0f,
                                   1.0f)
              .grade == LookLighting::for_preset(LightPreset::Dusk,
                                                 std::nullopt, 900.0f, 2.0f)
                            .grade);
    CHECK(LookGrade::of(LightPreset::Night) != LookGrade::of(LightPreset::Dusk));
    CHECK(LookGrade::of(LightPreset::Night) !=
          LookGrade::of(LightPreset::Interior));
}

void test_strip_runs_red_across_green_down_blue_by_square() {
    constexpr int size = 4;
    const auto identity_fn = [](const Vec3& c) { return c; };
    const std::vector<std::uint8_t> strip = LookGrade::strip(size, identity_fn);
    CHECK_EQ(std::size_t(size * size * size * 4), strip.size());

    // Pixel (b size + r, g) holds (r, g, b) / (size - 1).
    const auto pixel = [&strip](int x, int y) {
        const auto at = static_cast<std::size_t>((y * size * size + x) * 4);
        return std::vector<int>{strip[at], strip[at + 1], strip[at + 2],
                                strip[at + 3]};
    };
    CHECK((pixel(0, 0) == std::vector<int>{0, 0, 0, 255}));
    CHECK((pixel(3, 0) == std::vector<int>{255, 0, 0, 255}));
    CHECK((pixel(0, 3) == std::vector<int>{0, 255, 0, 255}));
    CHECK((pixel(12, 0) == std::vector<int>{0, 0, 255, 255}));
    CHECK((pixel(5, 2) == std::vector<int>{85, 170, 85, 255}));

    // The engine reads it back as the identity.
    const ColourGrade grade =
        ColourGrade::from_strip(strip.data(), strip.size(), size);
    const ColourGrade identity = ColourGrade::identity(size);
    for (int i = 0; i < size; ++i) {
        CHECK(gap(identity.at(i, size - 1 - i, i),
                       grade.at(i, size - 1 - i, i)) < 1e-3f);
    }
}

void test_grades_are_subtle_and_keep_the_ends() {
    for (const LightPreset preset : presets) {
        const ColourGrade& grade = *LookGrade::of(preset);
        const int top = grade.size() - 1;
        CHECK(gap(Vec3::one(), grade.at(top, top, top)) < 0.01f);
        CHECK(gap(Vec3::zero(), grade.at(0, 0, 0)) < 0.05f);
        for (int i = 0; i <= top; i += 4) {
            const float v = static_cast<float>(i) / static_cast<float>(top);
            CHECK(gap(Vec3{v, v, v}, grade.at(i, i, i)) < 0.06f);
        }
    }
}

void test_night_shadows_go_blue_dusk_mids_warm() {
    // Black stays black: the night sky is (0, 0, 0), not a dark blue.
    CHECK(LookGrade::apply(Vec3::zero(), LookGrade::night_shadows(),
                           LookGrade::night_mids()) == Vec3::zero());
    const Vec3 night = LookGrade::apply(Vec3{0.15f, 0.15f, 0.15f},
                                        LookGrade::night_shadows(),
                                        LookGrade::night_mids());
    CHECK(night.z > night.x);
    const Vec3 dusk = LookGrade::apply(Vec3{0.5f, 0.5f, 0.5f},
                                       LookGrade::dusk_shadows(),
                                       LookGrade::dusk_mids());
    CHECK(dusk.x > dusk.z);
}

// ---- LookVolumetricTests ----------------------------------------------------

void test_each_preset_has_its_own_haze() {
    for (const LightPreset preset : presets) {
        const auto haze = LookLighting::volumetric_of(
            preset, Os::Windows, ShadowQuality::High, ParticleLevel::High);
        CHECK(haze.has_value());
        if (!haze) {
            continue;
        }
        const LookLighting::Haze look = LookLighting::haze_of(preset);
        CHECK(haze->density == look.density);
        CHECK(haze->colour == look.colour);
        CHECK(haze->anisotropy == look.anisotropy);
        CHECK(haze->distance == look.distance);
        CHECK(haze->sun == look.sun);
        CHECK(haze->quality == VolumetricQuality::High);
    }
}

void test_interiors_are_dustier_than_the_night() {
    CHECK(LookLighting::haze_of(LightPreset::Interior).density >
          LookLighting::haze_of(LightPreset::Night).density);
    CHECK(LookLighting::haze_of(LightPreset::Night).density >=
          LookLighting::haze_of(LightPreset::Dusk).density);
}

// Dusk: the depth cue thickens late, so the far hills keep their outlines;
// night and interiors keep DOS's linear cue.
void test_only_dusk_curves_the_depth_cue() {
    CHECK(LookLighting::cue_exponent(LightPreset::Dusk) ==
          LookLighting::dusk_cue_exponent);
    CHECK(LookLighting::dusk_cue_exponent > 1.0f);
    CHECK(LookLighting::cue_exponent(LightPreset::Night) == 1.0f);
    CHECK(LookLighting::cue_exponent(LightPreset::Interior) == 1.0f);
}

void test_phones_and_no_shadows_take_the_closed_form() {
    struct Case {
        Os os;
        ShadowQuality shadows;
        VolumetricQuality quality;
    };
    const Case cases[] = {
        {Os::Android, ShadowQuality::High, VolumetricQuality::Low},
        {Os::Android, ShadowQuality::Off, VolumetricQuality::Low},
        {Os::Windows, ShadowQuality::Low, VolumetricQuality::High},
        // No shadowed lights to march through: the closed form.
        {Os::Windows, ShadowQuality::Off, VolumetricQuality::Low},
        {Os::Linux, ShadowQuality::High, VolumetricQuality::High},
    };
    for (const Case& c : cases) {
        const auto haze = LookLighting::volumetric_of(
            LightPreset::Interior, c.os, c.shadows, ParticleLevel::High);
        CHECK((haze.has_value() && haze->quality == c.quality));
    }
}

// PARTICLES picks the haze's cost: Off none, Low the quarter-resolution
// closed form, High the shafts (with shadows on).
void test_particles_pick_the_quality() {
    struct Case {
        ShadowQuality shadows;
        ParticleLevel particles;
        std::optional<VolumetricQuality> quality;
    };
    const Case cases[] = {
        {ShadowQuality::High, ParticleLevel::Off, std::nullopt},
        {ShadowQuality::High, ParticleLevel::Low, VolumetricQuality::Low},
        {ShadowQuality::High, ParticleLevel::High, VolumetricQuality::High},
        {ShadowQuality::Low, ParticleLevel::Low, VolumetricQuality::Low},
        {ShadowQuality::Off, ParticleLevel::High, VolumetricQuality::Low},
    };
    for (const Case& c : cases) {
        const auto haze = LookLighting::volumetric_of(
            LightPreset::Interior, Os::Windows, c.shadows, c.particles);
        CHECK_EQ(c.quality.has_value(), haze.has_value());
        CHECK((!haze || (c.quality && haze->quality == *c.quality)));
    }
}

void test_particles_off_turns_it_off() {
    for (const Os os : {Os::Windows, Os::Android}) {
        CHECK(!LookLighting::volumetric_of(LightPreset::Night, os,
                                           ShadowQuality::High,
                                           ParticleLevel::Off)
                   .has_value());
    }
}

// ---- LookBounceTests --------------------------------------------------------

void test_ambient_scales_the_bounce() {
    for (const LightPreset preset : presets) {
        CHECK(close(LookLighting::bounce_of(preset),
                    LookLighting::for_preset(preset, std::nullopt, 4000.0f,
                                             1.0f)
                        .irradiance_scale));
        CHECK(close(LookLighting::bounce_of(preset) * 0.5f,
                    LookLighting::for_preset(preset, std::nullopt, 4000.0f,
                                             1.0f, ShadowQuality::High, 0.5f)
                        .irradiance_scale,
                    1e-6f));
    }
}

void test_interiors_lift_the_bounce_a_little() {
    const float interior = LookLighting::bounce_of(LightPreset::Interior);
    CHECK((interior >= 1.0f && interior <= 4.0f));
    CHECK(LookLighting::bounce_of(LightPreset::Night) == 1.0f);
}

void test_dark_rooms_stay_dark() {
    for (const LightPreset preset : presets) {
        CHECK(LookLighting::exposure_of(preset).max <= 1.25f);
    }
}

// ---- BounceFloorTests -------------------------------------------------------

/// A 2x2x2 volume (to_bytes' layout): probe 0 valid and dark (a roofed room
/// no lamp reaches), probe 1 valid and lit, the rest invalid.
std::shared_ptr<const IrradianceVolume> room_volume(float lit) {
    constexpr std::size_t header = 36;
    constexpr std::size_t half = 2;
    std::vector<std::uint8_t> bytes =
        IrradianceVolume(Vec3::zero(), 48.0f, 2, 2, 2).to_bytes();
    const std::size_t valid_at =
        header + 8 * IrradianceVolume::probe_coefficients * half;
    bytes[valid_at] = 1;
    bytes[valid_at + 1] = 1;
    for (int colour = 0; colour < IrradianceVolume::colours; colour++) {
        const std::uint16_t value = retroeng::render::half_float::from_float(lit);
        const std::size_t at =
            header + (IrradianceVolume::probe_coefficients + colour * 4) * half;
        bytes[at] = static_cast<std::uint8_t>(value & 0xff);
        bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    return std::make_shared<const IrradianceVolume>(
        IrradianceVolume::from_bytes(bytes.data(), bytes.size()));
}

// MAP.353: its roofed rooms bake ~0 bounced light, so ENHANCED showed black
// at any exposure. Interiors get a floor; lit probes and other presets keep
// the bake.
void test_interiors_floor_the_bounce() {
    const auto volume = room_volume(0.035f);
    const auto floored = LookLighting::floored(volume, LightPreset::Interior);
    REQUIRE(floored != nullptr);
    for (int colour = 0; colour < IrradianceVolume::colours; colour++) {
        CHECK(close(floored->coefficients(0, colour).x,
                    LookLighting::interior_bounce_floor, 1e-4f));
        CHECK(close(floored->coefficients(1, colour).x, 0.035f, 1e-4f));
    }
    CHECK(!floored->is_valid(2));
    CHECK(LookLighting::floored(volume, LightPreset::Night) == volume);
    CHECK(LookLighting::floored(volume, LightPreset::Dusk) == volume);
    CHECK(LookLighting::floored(nullptr, LightPreset::Interior) == nullptr);
}

// ---- GroundShadowTests ------------------------------------------------------

// Night maps: the ground's faceted shadow drew dark bands along the cell
// edges; the engine's terminator fade trusts the shadow less there, so the
// ground casts the sun's shadow again.
void test_the_ground_casts_the_suns_shadow() {
    const Material ground =
        Terrain::ground_material(TextureHandle{}, TextureHandle{});
    CHECK(!ground.shadowless);
    CHECK((ground ==
           Material{TextureHandle{}, TextureHandle{}, Vec4::one(), 1,
                    retroeng::render::RenderState::double_sided(),
                    retroeng::render::Shading::Lit}));
}

void test_every_preset_fades_the_shadow_terminator() {
    for (const LightPreset preset : presets) {
        CHECK(LookLighting::for_preset(preset, std::nullopt, 8000.0f, 1.0f)
                  .shadow_terminator == ShadowTerminator::Fade);
    }
}

// Measured cheaper in ENHANCED: the haze marches 2 lamps, not 4, and the
// lamps' shadows take one fetch; the sun keeps its own filter.
void test_lamp_shadow_costs() {
    for (const LightPreset preset : presets) {
        const Lighting lighting =
            LookLighting::for_preset(preset, std::nullopt, 8000.0f, 1.0f);
        CHECK(lighting.point_shadow_filter == ShadowFilter::Single);
        CHECK(lighting.shadow_filter == Lighting{}.shadow_filter);

        const auto haze = LookLighting::volumetric_of(
            preset, Os::Windows, ShadowQuality::High, ParticleLevel::High);
        CHECK((haze.has_value() && haze->marched_lights == 2));
    }
}

// ---- StaticCastersTests -----------------------------------------------------

void test_only_still_level_geometry_is_static() {
    CHECK(caster_of(LevelDraw::World, 1) == Caster::Static);
    CHECK(caster_of(LevelDraw::Ground, 1) == Caster::Static);
    // An animated texture's frame changes the draw.
    CHECK(caster_of(LevelDraw::World, 4) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::Mover, 1) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::Sprite, 1) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::Replacement, 1) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::Robot, 1) == Caster::Dynamic);
}

void test_a_mover_at_rest_is_static() {
    CHECK(caster_of(LevelDraw::Mover, 1, Motion::AtRest) == Caster::Static);
    CHECK(caster_of(LevelDraw::Mover, 4, Motion::AtRest) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::Robot, 1, Motion::AtRest) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::Sprite, 1, Motion::AtRest) == Caster::Dynamic);
    CHECK(caster_of(LevelDraw::World, 1, Motion::AtRest) == Caster::Static);
}

// Outdoors a robot past robot_shadow_reach casts no shadow (the sun's far
// cascades took most of its draws); indoors every robot casts.
void test_far_robots_outdoors_cast_no_shadow() {
    const Vec3 eye{100.0f, 50.0f, -200.0f};
    const Vec3 near = eye + Vec3{robot_shadow_reach - 10.0f, 0.0f, 0.0f};
    const Vec3 far = eye + Vec3{0.0f, 0.0f, -(robot_shadow_reach + 10.0f)};
    CHECK(!robot_shadowless(Sky::Outdoors, near, eye));
    CHECK(robot_shadowless(Sky::Outdoors, far, eye));
    CHECK(!robot_shadowless(Sky::Indoors, near, eye));
    CHECK(!robot_shadowless(Sky::Indoors, far, eye));
}

// ---- reflections (LookLighting.ReflectionsOf) -------------------------------

void test_reflections_need_probes() {
    CHECK(!LookLighting::reflections_of(nullptr, Os::Windows,
                                        ShadowQuality::High, Detail::High)
               .has_value());
    const Reflections::Probes none;
    CHECK(!LookLighting::reflections_of(&none, Os::Windows,
                                        ShadowQuality::High, Detail::High)
               .has_value());
}

}  // namespace

TEST_SUITE("look_g6") {

TEST_CASE("look_g6: test presets take agx auto exposure and grade") {
    test_presets_take_agx_auto_exposure_and_grade();
}

TEST_CASE("look_g6: test brightness still scales the exposure") {
    test_brightness_still_scales_the_exposure();
}

TEST_CASE("look_g6: test each preset keeps one grade") {
    test_each_preset_keeps_one_grade();
}

TEST_CASE("look_g6: test strip runs red across green down blue by square") {
    test_strip_runs_red_across_green_down_blue_by_square();
}

TEST_CASE("look_g6: test grades are subtle and keep the ends") {
    test_grades_are_subtle_and_keep_the_ends();
}

TEST_CASE("look_g6: test night shadows go blue dusk mids warm") {
    test_night_shadows_go_blue_dusk_mids_warm();
}

TEST_CASE("look_g6: test each preset has its own haze") {
    test_each_preset_has_its_own_haze();
}

TEST_CASE("look_g6: test interiors are dustier than the night") {
    test_interiors_are_dustier_than_the_night();
}

TEST_CASE("look_g6: test phones and no shadows take the closed form") {
    test_phones_and_no_shadows_take_the_closed_form();
}

TEST_CASE("look_g6: test particles pick the quality") {
    test_particles_pick_the_quality();
}

TEST_CASE("look_g6: test particles off turns it off") {
    test_particles_off_turns_it_off();
}

TEST_CASE("look_g6: test ambient scales the bounce") {
    test_ambient_scales_the_bounce();
}

TEST_CASE("look_g6: test interiors lift the bounce a little") {
    test_interiors_lift_the_bounce_a_little();
}

TEST_CASE("look_g6: test only dusk curves the depth cue") {
    test_only_dusk_curves_the_depth_cue();
}

TEST_CASE("look_g6: test dark rooms stay dark") {
    test_dark_rooms_stay_dark();
}

TEST_CASE("look_g6: test interiors floor the bounce") {
    test_interiors_floor_the_bounce();
}

TEST_CASE("look_g6: test the ground casts the suns shadow") {
    test_the_ground_casts_the_suns_shadow();
}

TEST_CASE("look_g6: test every preset fades the shadow terminator") {
    test_every_preset_fades_the_shadow_terminator();
}

TEST_CASE("look_g6: test only still level geometry is static") {
    test_only_still_level_geometry_is_static();
}

TEST_CASE("look_g6: test a mover at rest is static") {
    test_a_mover_at_rest_is_static();
}

TEST_CASE("look_g6: test far robots outdoors cast no shadow") {
    test_far_robots_outdoors_cast_no_shadow();
}

TEST_CASE("look_g6: test reflections need probes") {
    test_reflections_need_probes();
}

TEST_CASE("look_g6: test lamp shadow costs") {
    test_lamp_shadow_costs();
}

}  // TEST_SUITE

}  // namespace skynet_tests
