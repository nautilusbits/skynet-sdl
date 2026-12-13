#include "support/test_support.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/triangle_grid.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/weapons/impact_pieces.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_data.h"
#include "render/weapons/weapon_renderer.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

using skynet::enemies::Robots;
using skynet::weapons::AmmoFamily;
using skynet::weapons::AmmoRecord;
using skynet::weapons::Effect;
using skynet::weapons::EffectKind;
using skynet::weapons::EffectPose;
using skynet::weapons::ImpactPieces;
using skynet::weapons::PoolRecord;
using skynet::weapons::ProjectilePose;
using skynet::weapons::Shooter;
using skynet::weapons::WeaponFrame;
using skynet::weapons::WeaponRecord;
using skynet::weapons::WeaponRenderer;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Material;
using retroeng::render::Shading;
using skynet::Look;

namespace {

bool near(float expected, float actual, float tolerance = 1e-3f) {
    return std::fabs(expected - actual) <= tolerance;
}

/// A table with a bolt (record 3) and a thrown, lobbed body (record 15) whose
/// ammo carries a sprite; the records are what the frame's poses copy.
WeaponTable frame_table() {
    std::vector<WeaponRecord> weapons;
    for (int i = 0; i < WeaponTable::weapon_count; ++i) {
        weapons.push_back(WeaponRecord(i, "W" + std::to_string(i), -1, 0, 0, 4,
                                       0, 0, 0, -1, -1, 1, -1, -1, 0, 0));
    }
    weapons[3] = WeaponRecord(3, "ROCKET", 1, 1200, 0, 2, 5, 0, 0, -1, 0, 1,
                              -1, -1, 0, 0);
    weapons[15] = WeaponRecord(15, "MOLOTOV", 2, 500, 392, 1, 0, 0, 0, -1, 1,
                               1, -1, -1, 0, 0);

    std::vector<AmmoRecord> ammo;
    ammo.emplace_back(0, AmmoFamily::Hitscan, "", 0, -1, 10, 0, 0, -1, -1, 0,
                      0, 0, 0);
    // A bolt with a model and a blast.
    ammo.emplace_back(1, AmmoFamily::Bolt, "ROCK.3D", 0, 3, -50, 120, 120, -1,
                      -1, 0, 0, 2, 1);
    // A lobbed body drawn as its sprite (bank 200, record 5).
    ammo.emplace_back(2, AmmoFamily::Gravity, "GREN.3D", (200 << 7) | 5, 3, -50,
                      0, 35, -1, -1, 0, 0, 0, 0);

    std::vector<PoolRecord> pools{{10, 12}, {4, 5}};
    return WeaponTable(std::move(weapons), std::move(ammo), std::move(pools),
                       {3, 15}, "test");
}

void capture_effects_test() {
    const WeaponTable table = frame_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);

    // An explosion far enough off the eye to become an effect (it is drawn
    // bigger than 140 units by its radius, capped by the distance).
    weapons.explosion(Vec3{0.0f, 0.0f, -100.0f}, 358, 100.0f);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.effects().size());
    CHECK_EQ(static_cast<std::size_t>(1), weapons.blasts().size());

    WeaponFrame frame;
    WeaponRenderer::capture(weapons, frame);
    CHECK_EQ(static_cast<std::size_t>(1), frame.effects.size());
    if (!frame.effects.empty()) {
        const EffectPose& pose = frame.effects[0];
        CHECK_EQ(358, pose.bank);
        CHECK_EQ(0, pose.record);
        CHECK(pose.kind == EffectKind::Explosion);
        CHECK(near(-100.0f, pose.position.z));
        CHECK(near(weapons.effects()[0].size, pose.size));
        CHECK_EQ(weapons.effects()[0].frame(), pose.frame);
    }

    CHECK_EQ(static_cast<std::size_t>(1), frame.blasts.size());
    if (!frame.blasts.empty()) {
        CHECK(near(-100.0f, frame.blasts[0].at.z));
        CHECK(near(weapons.blasts()[0].radius, frame.blasts[0].radius));
        CHECK_EQ(weapons.blasts()[0].seed, frame.blasts[0].seed);
    }

    // The frame keeps what it caught: the weapon system moving on does not
    // change it.
    weapons.explosion(Vec3{0.0f, 0.0f, -300.0f}, 358, 100.0f);
    CHECK_EQ(static_cast<std::size_t>(1), frame.effects.size());
    CHECK_EQ(static_cast<std::size_t>(2), weapons.effects().size());
}

void capture_projectiles_test() {
    const WeaponTable table = frame_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);
    const Shooter s;

    CHECK(weapons.fire_record(3, s) ==
          skynet::weapons::FireResult::Fired);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());

    WeaponFrame frame;
    WeaponRenderer::capture(weapons, frame);
    CHECK_EQ(static_cast<std::size_t>(1), frame.projectiles.size());
    if (!frame.projectiles.empty()) {
        const ProjectilePose& pose = frame.projectiles[0];
        CHECK(!pose.lobbed);
        CHECK(std::string("ROCK.3D") == pose.ammo.model);
        CHECK(pose.velocity.length() > 0.0f);
    }

    // A thrown body is lobbed and keeps its sprite.
    weapons.tick(skynet::weapons::WeaponInput{}, s, 0.6f);
    CHECK(weapons.fire_record(15, s) ==
          skynet::weapons::FireResult::Fired);
    CHECK_EQ(static_cast<std::size_t>(2), weapons.projectiles().size());
    WeaponRenderer::capture(weapons, frame);
    CHECK_EQ(static_cast<std::size_t>(2), frame.projectiles.size());
    if (frame.projectiles.size() == 2) {
        const ProjectilePose& pose = frame.projectiles[1];
        CHECK(pose.lobbed);
        CHECK(std::string("GREN.3D") == pose.ammo.model);
        CHECK_EQ((200 << 7) | 5, pose.ammo.sprite);
    }

    // The frame's records are copies: clearing the system leaves them.
    weapons.clear();
    CHECK_EQ(static_cast<std::size_t>(2), frame.projectiles.size());
}

void capture_pieces_test() {
    const WeaponTable table = frame_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);

    const int spawned = weapons.pieces.spawn(
        3, 1, Vec3{10.0f, 20.0f, 30.0f}, Vec3{0.0f, 0.0f, -1.0f},
        Vec3{0.0f, 1.0f, 0.0f});
    CHECK(spawned > 0);
    CHECK_EQ(spawned, weapons.pieces.high());

    WeaponFrame frame;
    WeaponRenderer::capture(weapons, frame);
    CHECK_EQ(weapons.pieces.high(), frame.piece_count());
    if (frame.piece_count() > 0) {
        CHECK(frame.slots()[0].active);
        CHECK(near(10.0f, frame.slots()[0].position.x));
    }

    // The next capture replaces the caught slots.
    weapons.pieces.clear();
    WeaponRenderer::capture(weapons, frame);
    CHECK_EQ(0, frame.piece_count());
}

void capture_puffs_test() {
    const WeaponTable table = frame_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);

    // A hitscan gun at the empty world leaves no puff; one aimed at a wall
    // would. Capture of none is empty either way.
    WeaponFrame frame;
    WeaponRenderer::capture(weapons, frame);
    CHECK(frame.puffs.empty());
    CHECK(frame.blasts.empty());
    CHECK(frame.effects.empty());
    CHECK(frame.projectiles.empty());
    CHECK_EQ(0, frame.piece_count());
}

// Issue #63: ORIGINAL draws every bolt's model at DOS's 1:1 (the 2x fatten
// was the Godot port's); ENHANCED draws a laser as a thin, long streak that
// shines by itself (a bright unlit core into the glow), not a lit ice shard.
// Rockets keep their lit model.
Material lit_bolt() {
    Material lit;
    lit.colour = Vec4{1.0f, 1.0f, 1.0f, 1.0f};
    lit.frame_count = 1;
    lit.shading = Shading::Lit;
    lit.shadowless = true;
    return lit;
}

void enhanced_laser_streak_test() {
    const Material lit = lit_bolt();
    for (const char* model : {"LASER1.3D", "laser2.3d", "LASER3.3D"}) {
        const Vec2 dos = WeaponRenderer::bolt_scale(model, Look::Original);
        CHECK((dos.x == 1.0f && dos.y == 1.0f));
        CHECK(WeaponRenderer::bolt_material(lit, model, Look::Original) == lit);

        const Vec2 scale = WeaponRenderer::bolt_scale(model, Look::Enhanced);
        CHECK(scale.x < 1.0f);  // thinner than DOS's model
        CHECK(scale.y > 1.0f);  // longer along its flight
        const Material core =
            WeaponRenderer::bolt_material(lit, model, Look::Enhanced);
        CHECK(core.shading == Shading::Unlit);
        CHECK((core.colour.x > 1.0f && core.colour.y > 1.0f &&
               core.colour.z > 1.0f));
    }
}

void rocket_keeps_model_test() {
    const Material lit = lit_bolt();
    for (const Look look : {Look::Original, Look::Enhanced}) {
        const Vec2 scale = WeaponRenderer::bolt_scale("ROCKET.3D", look);
        CHECK((scale.x == 1.0f && scale.y == 1.0f));
        CHECK(WeaponRenderer::bolt_material(lit, "ROCKET.3D", look) == lit);
    }
}

void draws_sprite_test() {
    // DOS draws none for the player's shots, nor for a robot but a walker.
    for (const Look look : {Look::Original, Look::Enhanced}) {
        CHECK(!WeaponRenderer::draws_sprite(EffectKind::OwnFlash, look));
        CHECK(WeaponRenderer::draws_sprite(EffectKind::Flash, look));
        CHECK(WeaponRenderer::draws_sprite(EffectKind::Impact, look));
    }

    CHECK(!WeaponRenderer::draws_sprite(EffectKind::AddedFlash, Look::Original));
    CHECK(WeaponRenderer::draws_sprite(EffectKind::AddedFlash, Look::Enhanced));
}

void robot_flash_test() {
    CHECK(Robots::flash_of(Robots::walker_state) == EffectKind::Flash);
    CHECK(Robots::flash_of(6) == EffectKind::AddedFlash);
    CHECK(Robots::flash_of(13) == EffectKind::AddedFlash);
}

// The enhanced look adds the muzzle flare (TEXTURE.219) to the scene: its
// dark brown rim must add nothing (a brown square round the flame
// otherwise), its flame stay whole. Colours: SKYNET.COL.
void glow_palette_test() {
    struct Entry {
        int index;
        std::uint8_t r, g, b;
        bool flame;
    };
    const Entry flare[] = {
        {5, 255, 255, 97, true},   {6, 255, 210, 67, true},
        {9, 255, 131, 0, true},    {14, 216, 111, 37, true},
        {115, 255, 191, 0, true},  {116, 151, 78, 26, false},
        {117, 112, 70, 41, false}, {118, 94, 57, 53, false},
    };
    std::vector<std::uint8_t> rgba(256 * 4, 0);
    for (const Entry& e : flare) {
        const std::size_t at = static_cast<std::size_t>(e.index) * 4;
        rgba[at] = e.r;
        rgba[at + 1] = e.g;
        rgba[at + 2] = e.b;
        rgba[at + 3] = 255;
    }

    const std::vector<std::uint8_t> glow = WeaponRenderer::glow_palette(
        skynet::formats::ByteSpan{rgba.data(), rgba.size()});
    REQUIRE_EQ(rgba.size(), glow.size());
    for (const Entry& e : flare) {
        const std::size_t at = static_cast<std::size_t>(e.index) * 4;
        CAPTURE(e.index);
        // Added: an opaque texel of the palette, black or the colour itself.
        CHECK_EQ(255, static_cast<int>(glow[at + 3]));
        if (e.flame) {
            CHECK_EQ(static_cast<int>(e.r), static_cast<int>(glow[at]));
            CHECK_EQ(static_cast<int>(e.g), static_cast<int>(glow[at + 1]));
            CHECK_EQ(static_cast<int>(e.b), static_cast<int>(glow[at + 2]));
            continue;
        }

        CHECK_EQ(0, static_cast<int>(glow[at]));
        CHECK_EQ(0, static_cast<int>(glow[at + 1]));
        CHECK_EQ(0, static_cast<int>(glow[at + 2]));
    }

    // Index 0 stays the cut-out.
    CHECK_EQ(0, static_cast<int>(glow[3]));
}

// Issue #104: a planted satchel stands on the floor as DOS's map sprite
// (FUN_00124619: its centre half its height + 2 over the floor), not
// centred on it.
void satchel_stands_test() {
    using retroeng::physics::Triangle;
    using retroeng::physics::TriangleGrid;
    constexpr float floor_y = -50.0f;
    constexpr float extent = 1000.0f;
    constexpr float height = 24.0f;
    constexpr float tick = 1.0f / 60.0f;
    constexpr int satchel = 19;

    const WeaponTable table = WeaponTable::shipped();
    retroeng::physics::CollisionWorld world;
    std::vector<Triangle> triangles{
        Triangle{Vec3{-extent, floor_y, -extent}, Vec3{-extent, floor_y, extent},
                 Vec3{extent, floor_y, extent}, -1},
        Triangle{Vec3{-extent, floor_y, -extent}, Vec3{extent, floor_y, extent},
                 Vec3{extent, floor_y, -extent}, -1}};
    TriangleGrid floor(std::move(triangles));
    world.add(floor);
    WeaponSystem weapons(table, world);

    skynet::weapons::WeaponInput input;
    input.throw_item = true;
    input.select_thrown = satchel;
    const Shooter shooter{Vec3{}, -1.5707963f, 0.0f, Vec3{}};
    weapons.tick(input, shooter, tick);
    for (int i = 0; i < 120; ++i) {
        weapons.tick(skynet::weapons::WeaponInput{}, shooter, tick);
    }
    REQUIRE_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());

    WeaponFrame frame;
    WeaponRenderer::capture(weapons, frame);
    REQUIRE_EQ(static_cast<std::size_t>(1), frame.projectiles.size());
    const Vec3 centre =
        WeaponRenderer::thrown_centre(frame.projectiles[0], height);
    CHECK(near(floor_y + 2.0f + height / 2.0f, centre.y, 0.5f));
}

}  // namespace

TEST_SUITE("weapon_renderer") {

TEST_CASE("weapon_renderer: enhanced laser streak test") {
    enhanced_laser_streak_test();
}

TEST_CASE("weapon_renderer: rocket keeps model test") {
    rocket_keeps_model_test();
}

TEST_CASE("weapon_renderer: draws sprite test") {
    draws_sprite_test();
}

TEST_CASE("weapon_renderer: robot flash test") {
    robot_flash_test();
}

TEST_CASE("weapon_renderer: capture effects test") {
    capture_effects_test();
}

TEST_CASE("weapon_renderer: capture projectiles test") {
    capture_projectiles_test();
}

TEST_CASE("weapon_renderer: capture pieces test") {
    capture_pieces_test();
}

TEST_CASE("weapon_renderer: capture puffs test") {
    capture_puffs_test();
}

TEST_CASE("weapon_renderer: glow palette test") {
    glow_palette_test();
}

TEST_CASE("weapon_renderer: satchel stands test") {
    satchel_stands_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
