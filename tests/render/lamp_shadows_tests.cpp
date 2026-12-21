// Port of SkyNet.Game.Tests/Enhanced/LampShadowsTests.cs (aa887e47, GitHub
// #61) and of ShotLightsTests.cs' weapon shadow cases (GitHub #5, #17, #61,
// e79a889b): the map lamps that get the engine's shadowed slots, and which of
// the weapons' lights cast shadows.

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/triangle_grid.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/lights.h"
#include "retroeng/render/point_light.h"
#include "render/enhanced/game_lights.h"
#include "render/enhanced/lamp_shadows.h"
#include "world/lights/level_lights.h"
#include "render/enhanced/look_lighting.h"
#include "render/enhanced/shot_lights.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using retroeng::render::Lighting;
using retroeng::render::PointLight;
using retroeng::render::ShadowQuality;
using retroeng::render::ShadowRole;
using retroeng::render::light_falloff::energy_at_ref;
using skynet::Damage;
using skynet::Damageable;
using skynet::enhanced::GameLights;
using skynet::enhanced::LampShadows;
using Site = skynet::enhanced::LampShadows::Site;
using skynet::lights::LevelLights;
using skynet::enhanced::LightPreset;
using skynet::enhanced::LookLighting;
using skynet::enhanced::PlayKind;
using skynet::enhanced::ShotClass;
using skynet::enhanced::ShotLightTable;
using skynet::weapons::AmmoFamily;
using skynet::weapons::AmmoRecord;
using skynet::weapons::Effect;
using skynet::weapons::EffectKind;
using skynet::weapons::FireResult;
using skynet::weapons::Shooter;
using skynet::weapons::WeaponInput;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;

// ---- LampShadowsTests -------------------------------------------------------

constexpr float lamp_range = 600.0f;
/// The engine's slots before 0.59 (the rules below read easiest with two).
constexpr int two_slots = 2;

PointLight lamp(float x, float energy = 1.0f) {
    return PointLight{Vec3{x, 0.0f, 0.0f}, Vec3::one(), lamp_range, energy};
}

std::vector<PointLight> lamps(std::initializer_list<float> xs) {
    std::vector<PointLight> out;
    for (const float x : xs) {
        out.push_back(lamp(x));
    }
    return out;
}

/// The shadowed lights' x among the first `count` (all: -1).
std::vector<float> shadowed(const std::vector<PointLight>& lights,
                            int count = -1) {
    const std::size_t n = count < 0 ? lights.size()
                                    : static_cast<std::size_t>(count);
    std::vector<float> xs;
    for (std::size_t i = 0; i < n; ++i) {
        if (lights[i].casts_shadow) {
            xs.push_back(lights[i].position.x);
        }
    }
    return xs;
}

std::vector<PointLight> mark(LampShadows& shadows,
                             const std::vector<PointLight>& lamp_lights,
                             const Vec3& eye, float seconds = 0.0f,
                             ShadowQuality quality = ShadowQuality::High,
                             int weapon_casters = 0, int flashes = 0) {
    std::vector<PointLight> lights = lamp_lights;
    for (int i = 0; i < weapon_casters + flashes; ++i) {
        PointLight weapon{eye, Vec3::one(), lamp_range, 1.0f};
        weapon.casts_shadow = true;
        weapon.shadow_role = i < weapon_casters ? ShadowRole::Lamp
                                                : ShadowRole::Flash;
        lights.push_back(weapon);
    }

    shadows.mark(lights, 0, static_cast<int>(lamp_lights.size()), eye, seconds,
                 quality, Site::Outdoor);
    return lights;
}

void test_the_nearest_lamps_take_the_slots() {
    LampShadows shadows(two_slots);
    const auto lit = mark(shadows, lamps({-900, 100, 400, 2000}), Vec3{});
    CHECK((shadowed(lit, 4) == std::vector<float>{100.0f, 400.0f}));
}

void test_a_brighter_lamp_outranks_a_nearer_one() {
    LampShadows shadows(two_slots);
    const std::vector<PointLight> lights{lamp(300), lamp(350), lamp(500, 6.0f)};
    CHECK((shadowed(mark(shadows, lights, Vec3{})) ==
           std::vector<float>{300.0f, 500.0f}));
}

void test_no_shadows_off() {
    LampShadows shadows(two_slots);
    CHECK(shadowed(mark(shadows, lamps({100, 200}), Vec3{}, 0.0f,
                        ShadowQuality::Off))
              .empty());
}

void test_low_shadows_the_lamps_too() {
    LampShadows shadows(two_slots);
    CHECK_EQ(std::size_t(2),
             shadowed(mark(shadows, lamps({100, 200, 300}), Vec3{}, 0.0f,
                           ShadowQuality::Low))
                 .size());
}

// Walking past two lamps the slot doesn't flip at the midpoint, only once the
// new one clearly matters more (each flip redraws a still map).
void test_a_held_lamp_stays_until_clearly_beaten() {
    // Firing: one slot left to the lamps.
    LampShadows shadows(two_slots);
    const auto two = lamps({0, 1000});
    const auto at = [&](float x) {
        return shadowed(mark(shadows, two, Vec3{x, 0.0f, 0.0f}, 0.0f,
                             ShadowQuality::High, 1),
                        2);
    };

    CHECK((at(100) == std::vector<float>{0.0f}));
    // Past the midpoint: the far lamp is nearer now, but not by the margin.
    CHECK((at(550) == std::vector<float>{0.0f}));
    // Close to the far lamp: it wins.
    CHECK((at(700) == std::vector<float>{1000.0f}));
    CHECK((at(450) == std::vector<float>{1000.0f}));
}

void test_a_lamp_switched_off_frees_its_slot() {
    LampShadows shadows(two_slots);
    mark(shadows, lamps({100, 200, 900}), Vec3{});
    const auto lit =
        mark(shadows, {lamp(100), lamp(200, 0.0f), lamp(900)}, Vec3{});
    CHECK((shadowed(lit, 3) == std::vector<float>{100.0f, 900.0f}));
}

// A shadowed blast keeps its slot: one lamp shadows while it shines and for
// weapon_hold_seconds after.
void test_a_blast_keeps_its_slot_a_while() {
    LampShadows shadows(two_slots);
    const auto three = lamps({100, 200, 300});
    CHECK_EQ(std::size_t(1),
             shadowed(mark(shadows, three, Vec3{}, 1.0f, ShadowQuality::High, 1),
                      3)
                 .size());
    CHECK_EQ(std::size_t(1),
             shadowed(mark(shadows, three, Vec3{}, 1.1f), 3).size());
    CHECK_EQ(std::size_t(2),
             shadowed(mark(shadows, three, Vec3{},
                           1.0f + LampShadows::weapon_hold_seconds + 0.1f),
                      3)
                 .size());
}

void test_two_blasts_leave_no_lamp_a_slot() {
    LampShadows shadows(two_slots);
    const auto lit = mark(shadows, lamps({100, 200}), Vec3{}, 0.0f,
                          ShadowQuality::High, 2);
    CHECK(shadowed(lit, 2).empty());
    CHECK_EQ(std::size_t(2), shadowed(lit).size());
}

// GitHub #61: the soldier's flash shadows in the engine's flash slot
// (Lighting::flash_shadow_slots), so the lamps keep all theirs while firing.
void test_the_flash_takes_no_lamp_slot() {
    LampShadows shadows(two_slots);
    const auto three = lamps({100, 200, 300});
    const std::vector<float> both{100.0f, 200.0f};
    CHECK(shadowed(mark(shadows, three, Vec3{}, 1.0f, ShadowQuality::High, 0,
                        1),
                   3) == both);
    CHECK(shadowed(mark(shadows, three, Vec3{}, 1.1f), 3) == both);
}

// A new map's clock starts again: the hold of the last one's firing doesn't
// carry.
void test_a_clock_going_back_forgets_the_firing() {
    LampShadows shadows(two_slots);
    mark(shadows, lamps({100, 200}), Vec3{}, 50.0f, ShadowQuality::High, 1);
    CHECK_EQ(std::size_t(2),
             shadowed(mark(shadows, lamps({100, 200}), Vec3{}, 0.5f)).size());
}

// The engine shadows up to Lighting::most_point_shadows lights: SHADOWS picks
// how many (a phone fewer), and the lamps fill what the weapons leave.
void test_high_shadows_many_lamps() {
    const int slots =
        LampShadows::slots_for(ShadowQuality::High, Site::Outdoor);
    std::vector<PointLight> many;
    for (int i = 1; i <= 40; ++i) {
        many.push_back(lamp(static_cast<float>(i) * 50.0f));
    }
    LampShadows shadows;
    const std::vector<float> xs = shadowed(mark(shadows, many, Vec3{}));
    CHECK_EQ(static_cast<std::size_t>(slots), xs.size());
    std::vector<float> nearest;
    for (int i = 1; i <= slots; ++i) {
        nearest.push_back(static_cast<float>(i) * 50.0f);
    }
    std::vector<float> sorted = xs;
    std::sort(sorted.begin(), sorted.end());
    CHECK(sorted == nearest);
}

void test_slots_grow_with_the_quality_and_fit_the_engine() {
    const int low = LampShadows::slots_for(ShadowQuality::Low, Site::Outdoor);
    const int high =
        LampShadows::slots_for(ShadowQuality::High, Site::Outdoor);
    CHECK_EQ(0, LampShadows::slots_for(ShadowQuality::Off, Site::Outdoor));
    CHECK((low >= 2 && low <= high - 1));
    CHECK((high >= 3 && high <= Lighting::most_point_shadows));
}

void test_the_lighting_asks_the_engine_for_the_same_slots() {
    const Lighting lighting =
        LookLighting::for_preset(LightPreset::Interior, std::nullopt, 9000.0f,
                                 1.0f, ShadowQuality::Low);
    CHECK_EQ(LampShadows::slots_for(ShadowQuality::Low, Site::Interior),
             lighting.point_shadow_count);
    CHECK(lighting.point_shadow_fade > 0.0f);
}

// An interior's High shadows at most 4 lamps, a quarter of an outdoor map's:
// each shadowed lamp costs every wall pixel in its reach a lookup (MAP.231's
// corridor at 3440x1440: 8 lamps 11.5 ms a frame, 4 lamps 9.9 ms, the look
// alike). Low shadows no more lamps there than High; the flash keeps its own
// slot either way.
void test_an_interior_shadows_fewer_lamps_at_high() {
    constexpr int interior_high_cap = 4;
    const int inside = LampShadows::slots_for(ShadowQuality::High,
                                              Site::Interior);
    const int outside = LampShadows::slots_for(ShadowQuality::High,
                                               Site::Outdoor);
    CHECK((inside > 0 && inside <= interior_high_cap));
    CHECK_EQ(outside / 4, inside);
    CHECK(LampShadows::slots_for(ShadowQuality::Low, Site::Interior) <=
          inside);
    CHECK_EQ(0, LampShadows::slots_for(ShadowQuality::Off, Site::Interior));

    const int flash = LampShadows::flash_slots_for(ShadowQuality::High);
    CHECK_EQ(inside + flash,
             LookLighting::for_preset(LightPreset::Interior, std::nullopt,
                                      9000.0f, 1.0f, ShadowQuality::High)
                 .point_shadow_count);
    CHECK_EQ(outside + flash,
             LookLighting::for_preset(LightPreset::Night, std::nullopt,
                                      9000.0f, 1.0f, ShadowQuality::High)
                 .point_shadow_count);

    // The interior's nearest lamps fill its slots, no more.
    std::vector<PointLight> many;
    for (int i = 1; i <= 40; ++i) {
        many.push_back(lamp(static_cast<float>(i) * 50.0f));
    }
    LampShadows shadows;
    shadows.mark(many, 0, static_cast<int>(many.size()), Vec3{}, 0.0f,
                 ShadowQuality::High, Site::Interior);
    std::vector<float> nearest;
    for (int i = 1; i <= inside; ++i) {
        nearest.push_back(static_cast<float>(i) * 50.0f);
    }
    std::vector<float> xs = shadowed(many);
    std::sort(xs.begin(), xs.end());
    CHECK(xs == nearest);
}

// GitHub #61: High keeps one slot past the lamps' for the soldier's flash (it
// shadows at High only), held between a burst's shots; Low and Off keep none.
void test_the_lighting_keeps_a_slot_for_the_flash() {
    const std::pair<ShadowQuality, int> cases[] = {
        {ShadowQuality::High, 1}, {ShadowQuality::Low, 0}, {ShadowQuality::Off, 0}};
    for (const auto& [quality, flash_slots] : cases) {
        const Lighting lighting = LookLighting::for_preset(
            LightPreset::Interior, std::nullopt, 9000.0f, 1.0f, quality);
        CHECK_EQ(flash_slots, lighting.flash_shadow_slots);
        CHECK_EQ(
            LampShadows::slots_for(quality, Site::Interior) + flash_slots,
            lighting.point_shadow_count);
        CHECK_EQ(flash_slots > 0, lighting.point_shadow_hold > 0.0f);
        CHECK((lighting.point_shadow_count >= 0 &&
               lighting.point_shadow_count <= Lighting::most_point_shadows));
    }
}

// ---- ShotLightsTests: the weapons' shadows ----------------------------------

constexpr float dt = 1.0f / 60.0f;

class Target : public Damageable {
public:
    Target(Vec3 centre, float radius) : centre_(centre), radius_(radius) {}
    Vec3 centre() const override { return centre_; }
    float radius() const override { return radius_; }
    bool alive() const override { return true; }
    void take_damage(const Damage&) override {}

private:
    Vec3 centre_;
    float radius_;
};

std::vector<PointLight> lit(const WeaponSystem& weapons,
                            ShadowQuality shadows = ShadowQuality::High,
                            PlayKind play = PlayKind::Campaign) {
    std::vector<PointLight> lights;
    GameLights::append(lights, weapons, &ShotLightTable::default_table(),
                       shadows, play);
    return lights;
}

/// A wall facing -X at x = `x`.
TriangleGrid wall(float x) {
    const Vec3 a{x, -1000.0f, -1000.0f};
    const Vec3 b{x, -1000.0f, 1000.0f};
    const Vec3 c{x, 1000.0f, 1000.0f};
    const Vec3 d{x, 1000.0f, -1000.0f};
    return TriangleGrid({Triangle{a, b, c, 7}, Triangle{a, c, d, 7}});
}

bool any_shadow(const std::vector<PointLight>& lights) {
    return std::any_of(lights.begin(), lights.end(),
                       [](const PointLight& l) { return l.casts_shadow; });
}

void fire_east(WeaponSystem& weapons) {
    WeaponInput input;
    input.fire = true;
    Shooter shooter;
    shooter.yaw = -3.14159265f / 2.0f;
    weapons.tick(input, shooter, dt);
    // The bullet flies to the wall while the muzzle flash still shows.
    for (int i = 0; i < 3; ++i) {
        weapons.tick(WeaponInput{}, shooter, dt);
    }
}

// GitHub #17: the soldier's own muzzle flash shadows at SHADOWS High in a
// campaign; the bullet's impact on the wall never (its shadows looked noisy).
void test_own_flash_shadows_at_high_only() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    TriangleGrid grid = wall(200.0f);
    world.add(grid);
    WeaponSystem weapons(table, world);
    fire_east(weapons);
    const auto& effects = weapons.effects();
    CHECK(std::any_of(effects.begin(), effects.end(), [](const auto& e) {
        return e.kind == EffectKind::OwnFlash;
    }));
    CHECK(std::any_of(effects.begin(), effects.end(), [](const auto& e) {
        return e.kind == EffectKind::Impact;
    }));

    const Vec3 blast = GameLights::explosion();
    const auto high = lit(weapons);
    int flashes = 0;
    int hits = 0;
    for (const PointLight& l : high) {
        if (l.colour == blast) {
            ++hits;
            CHECK(!l.casts_shadow);
        } else {
            ++flashes;
            CHECK(l.casts_shadow);
            // GitHub #61: a flash's shadow, full each shot, in its own slot.
            CHECK(l.shadow_role == ShadowRole::Flash);
        }
    }
    CHECK_EQ(1, flashes);
    CHECK_EQ(1, hits);
    CHECK(!any_shadow(lit(weapons, ShadowQuality::Low)));
    CHECK(!any_shadow(lit(weapons, ShadowQuality::High, PlayKind::Network)));
}

// A bullet's hit lights no more than a hand laser's: it lit like a grenade
// (3.0 over 600 u) and an uzi's burst flooded the room (owner, 2026-11-03).
void test_a_bullet_hit_lights_like_a_hand_laser_hit() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    TriangleGrid grid = wall(200.0f);
    world.add(grid);
    WeaponSystem weapons(table, world);
    fire_east(weapons);

    const auto hand = ShotLightTable::default_classes()[static_cast<std::size_t>(
        ShotClass::Hand)];
    int hits = 0;
    for (const PointLight& l : lit(weapons)) {
        if (!(l.colour == GameLights::explosion())) {
            continue;
        }
        ++hits;
        CHECK((l.range >= 1.0f && l.range <= hand.impact_radius));
        CHECK((l.energy >= 0.0f &&
               l.energy <= energy_at_ref(hand.impact_intensity)));
    }
    CHECK_EQ(1, hits);
}

// GitHub #17: a robot's flash, its bolt and a network player's laser light
// but never shadow.
void test_others_flashes_and_bolts_never_shadow() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    WeaponSystem weapons(table, world);
    Target robot(Vec3{0.0f, 40.0f, -200.0f}, 40.0f);
    const AmmoRecord* bolt = nullptr;
    const AmmoRecord* bullet = nullptr;
    for (const AmmoRecord& a : table.ammo) {
        if (bolt == nullptr && a.family == AmmoFamily::Bolt) {
            bolt = &a;
        }
        if (bullet == nullptr && a.family == AmmoFamily::Hitscan) {
            bullet = &a;
        }
    }
    CHECK((bolt != nullptr && bullet != nullptr));
    if (bolt == nullptr || bullet == nullptr) {
        return;
    }

    weapons.enemy_fire(robot, *bolt, Vec3{0.0f, 40.0f, -300.0f},
                       -Vec3::unit_z(), 1000.0f);
    weapons.enemy_fire(robot, *bullet, Vec3{0.0f, 40.0f, -300.0f},
                       -Vec3::unit_z(), 0.0f);
    Target player(Vec3{0.0f, 40.0f, 0.0f}, 40.0f);
    CHECK(weapons.remote_fire(11, Vec3{0.0f, 40.0f, -10.0f}, -Vec3::unit_z(),
                              &player));
    bool shone = false;
    Shooter away;
    away.eye = Vec3{0.0f, 75.0f, 2000.0f};
    for (int i = 0; i < 30; ++i) {
        const auto lights = lit(weapons);
        shone = shone || lights.size() >= 3;
        CHECK(!any_shadow(lights));
        weapons.tick(WeaponInput{}, away, dt);
    }
    CHECK(shone);
}

/// The first weapon whose shot is a blasting bolt (a rocket); -1: none.
int rocket_record(const WeaponTable& table) {
    for (std::size_t i = 0; i < table.weapons.size(); ++i) {
        const AmmoRecord* ammo = table.ammo_of(table.weapons[i]);
        if (ammo != nullptr && ammo->blasts() &&
            ammo->family == AmmoFamily::Bolt) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/// Ticks until the shots in flight are gone (at most ten seconds).
void land(WeaponSystem& weapons) {
    constexpr int most_ticks = 600;
    for (int i = 0; i < most_ticks && !weapons.projectiles().empty(); ++i) {
        weapons.tick(WeaponInput{}, Shooter{}, dt);
    }
}

/// The soldier's rocket from `eye` east into a wall at x = 900, burst there.
void own_rocket(WeaponSystem& weapons, int record, const Vec3& eye) {
    constexpr int most_ticks = 600;
    Shooter east;
    east.yaw = -3.14159265f / 2.0f;
    east.eye = eye;
    for (int i = 0; i < most_ticks; ++i) {
        if (weapons.fire_record(record, east) == FireResult::Fired) {
            break;
        }
        weapons.tick(WeaponInput{}, east, dt);
    }
    land(weapons);
}

/// The lamp-role lights that cast a shadow (the blasts').
std::vector<PointLight> shadowed_blasts(const std::vector<PointLight>& lights) {
    std::vector<PointLight> out;
    for (const PointLight& l : lights) {
        if (l.casts_shadow && l.shadow_role == ShadowRole::Lamp) {
            out.push_back(l);
        }
    }
    return out;
}

// GitHub #17: the soldier's own explosions shadow, the newest
// shadowed_blasts of them; none in a network game.
void test_newest_explosions_shadow_up_to_the_cap() {
    const WeaponTable table = WeaponTable::shipped();
    const int rocket = rocket_record(table);
    CHECK(rocket >= 0);
    if (rocket < 0) {
        return;
    }

    CollisionWorld world;
    TriangleGrid grid = wall(900.0f);
    world.add(grid);
    WeaponSystem weapons(table, world);
    // Every burst lives the whole test.
    weapons.effect_frames = [](int) { return 2400; };
    weapons.inventory().grant(rocket);
    const auto record = static_cast<std::size_t>(rocket);
    weapons.inventory().add_ammo(table.weapons[record].pool, 50);
    // Only the gun in hand counts its cooldown down (0x125b76).
    weapons.inventory().select(rocket);
    constexpr int blasts = GameLights::shadowed_blasts + 2;
    for (int i = 0; i < blasts; ++i) {
        own_rocket(weapons, rocket,
                   Vec3{0.0f, 0.0f, static_cast<float>(i) * 100.0f});
    }

    int bursts = 0;
    float newest = -1000.0f;
    for (const Effect& e : weapons.effects()) {
        if (e.kind == EffectKind::Explosion) {
            ++bursts;
            newest = std::max(newest, e.position.z);
        }
    }
    CHECK_EQ(blasts, bursts);
    const std::vector<PointLight> cast = shadowed_blasts(lit(weapons));
    CHECK_EQ(static_cast<std::size_t>(GameLights::shadowed_blasts),
             cast.size());
    // The newest: the last rocket's, the furthest south.
    for (const PointLight& l : cast) {
        CHECK(std::abs(l.position.z - newest) < 1.0f);
    }
    CHECK(!any_shadow(lit(weapons, ShadowQuality::High, PlayKind::Network)));
}

// A robot's rocket and a death's explosion light but never shadow: each held
// a lamp's slot for a second and made its still map drawn again.
void test_others_blasts_never_shadow() {
    const WeaponTable table = WeaponTable::shipped();
    const int rocket = rocket_record(table);
    CHECK(rocket >= 0);
    if (rocket < 0) {
        return;
    }

    CollisionWorld world;
    TriangleGrid grid = wall(900.0f);
    world.add(grid);
    WeaponSystem weapons(table, world);
    weapons.effect_frames = [](int) { return 2400; };
    Target robot(Vec3{0.0f, 40.0f, 0.0f}, 40.0f);
    const auto record = static_cast<std::size_t>(rocket);
    weapons.enemy_fire(robot, *table.ammo_of(table.weapons[record]),
                       Vec3{60.0f, 40.0f, 0.0f}, Vec3::unit_x(), 1000.0f);
    land(weapons);
    weapons.explosion(Vec3{0.0f, 0.0f, -1000.0f}, 358, 150.0f);

    int bursts = 0;
    for (const Effect& e : weapons.effects()) {
        bursts += e.kind == EffectKind::Explosion ? 1 : 0;
    }
    CHECK_EQ(2, bursts);
    const std::vector<PointLight> lights = lit(weapons);
    CHECK(std::any_of(lights.begin(), lights.end(), [](const PointLight& l) {
        return l.colour == GameLights::explosion();
    }));
    CHECK(!any_shadow(lights));
}

}  // namespace

TEST_SUITE("lamp_shadows") {

TEST_CASE("lamp_shadows: test the nearest lamps take the slots") {
    test_the_nearest_lamps_take_the_slots();
}

TEST_CASE("lamp_shadows: test a brighter lamp outranks a nearer one") {
    test_a_brighter_lamp_outranks_a_nearer_one();
}

TEST_CASE("lamp_shadows: test no shadows off") {
    test_no_shadows_off();
}

TEST_CASE("lamp_shadows: test low shadows the lamps too") {
    test_low_shadows_the_lamps_too();
}

TEST_CASE("lamp_shadows: test a held lamp stays until clearly beaten") {
    test_a_held_lamp_stays_until_clearly_beaten();
}

TEST_CASE("lamp_shadows: test a lamp switched off frees its slot") {
    test_a_lamp_switched_off_frees_its_slot();
}

TEST_CASE("lamp_shadows: test a blast keeps its slot a while") {
    test_a_blast_keeps_its_slot_a_while();
}

TEST_CASE("lamp_shadows: test two blasts leave no lamp a slot") {
    test_two_blasts_leave_no_lamp_a_slot();
}

TEST_CASE("lamp_shadows: test the flash takes no lamp slot") {
    test_the_flash_takes_no_lamp_slot();
}

TEST_CASE("lamp_shadows: test a clock going back forgets the firing") {
    test_a_clock_going_back_forgets_the_firing();
}

TEST_CASE("lamp_shadows: test high shadows many lamps") {
    test_high_shadows_many_lamps();
}

TEST_CASE("lamp_shadows: test slots grow with the quality and fit the engine") {
    test_slots_grow_with_the_quality_and_fit_the_engine();
}

TEST_CASE("lamp_shadows: test the lighting asks the engine for the same slots") {
    test_the_lighting_asks_the_engine_for_the_same_slots();
}

TEST_CASE("lamp_shadows: test an interior shadows fewer lamps at high") {
    test_an_interior_shadows_fewer_lamps_at_high();
}

TEST_CASE("lamp_shadows: test the lighting keeps a slot for the flash") {
    test_the_lighting_keeps_a_slot_for_the_flash();
}

TEST_CASE("lamp_shadows: test own flash shadows at high only") {
    test_own_flash_shadows_at_high_only();
}

TEST_CASE("lamp_shadows: test a bullet hit lights like a hand laser hit") {
    test_a_bullet_hit_lights_like_a_hand_laser_hit();
}

TEST_CASE("lamp_shadows: test others flashes and bolts never shadow") {
    test_others_flashes_and_bolts_never_shadow();
}

TEST_CASE("lamp_shadows: test newest explosions shadow up to the cap") {
    test_newest_explosions_shadow_up_to_the_cap();
}

TEST_CASE("lamp_shadows: test others blasts never shadow") {
    test_others_blasts_never_shadow();
}

}  // TEST_SUITE

}  // namespace skynet_tests
