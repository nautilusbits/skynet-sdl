// Robots since C# 1.1.0: per-segment hit points and hit triangles (issue #58),
// dormant teleport-in, the DOS bob, the soldier's trail and the CLASSIC
// hovers on it, hung guns, the death blast's pad, the robots as walls for the
// soldier and DOS's hull spheres. Ports of SegmentDamageTests,
// DormantRobotTests, DroneBobTests, HoverChaseTests, RobotCollidersTests,
// RobotBlastTests, SurfaceAtTests, TurretPlacementTests (hung guns) and the
// hull part of VehicleTests. The tests marked "data" need SKYNET_TEST_DATA
// (the installed game's folder) and are skipped without it.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/intersect.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "data/game_tables.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "formats/model3d.h"
#include "world/collision/level_collision.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/player_trail.h"
#include "gameplay/enemies/robot_colliders.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

using retroeng::TickInput;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::data::GameTables;
using skynet::formats::AisData;
using skynet::formats::AisFire;
using skynet::formats::AmmoType;
using skynet::formats::AisAnimBlock;
using skynet::formats::AisOp;
using skynet::formats::EnemySegment;
using skynet::formats::EnemyType;
using skynet::formats::GameData;
using skynet::Blast;
using skynet::Damage;
using skynet::DamageKind;
using skynet::DamageTargets;
using skynet::Damageable;
using skynet::LevelCollision;
using skynet::enemies::Enemy;
using skynet::enemies::EnemyModels;
using skynet::enemies::EnemyPart;
using skynet::enemies::PlayerTrail;
using skynet::enemies::RobotAi;
using skynet::enemies::RobotColliders;
using skynet::enemies::RobotSnapshot;
using skynet::enemies::Robots;
using skynet::enemies::SavedTrail;
using skynet::player::PlayerActions;
using skynet::player::PlayerController;
using skynet::vehicles::Hull;
using skynet::vehicles::VehicleController;
using skynet::missions::VehicleMode;
using skynet::weapons::EffectKind;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;

namespace {

constexpr float dos_dt = 1.0f / 35.0f;
constexpr float dt60 = 1.0f / 60.0f;
const Vec3 air{0.0f, 500.0f, 0.0f};

bool near(float expected, float actual, float tolerance) {
    return std::fabs(expected - actual) <= tolerance;
}

/// The game's own data when SKYNET_TEST_DATA names its folder.
std::unique_ptr<GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    return GameData::open(dir);
}

int type_of(const std::string& name) {
    for (const EnemyType& t : GameTables::ais()->types()) {
        if (t.name == name) {
            return t.index;
        }
    }
    return -1;
}

std::vector<Triangle> quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    return {{a, b, c, -1}, {a, c, d, -1}};
}

std::vector<Triangle> big_floor(float half) {
    return quad({-half, 0.0f, -half}, {-half, 0.0f, half}, {half, 0.0f, half},
                {half, 0.0f, -half});
}

// ---------------------------------------------------------------- synthetic

/// A base (state 2 turret, 200 hp) carrying one gun (125 hp) that carries a
/// pod (100 hp): the gun tower's tree, without models.
AisData tower_ais() {
    EnemyType base;
    base.index = 0;
    base.name = "base";
    base.state = 2;
    base.hit_points = 200;
    base.segments.push_back(EnemySegment{1, 0, -40, 0, 0, 0, 0});
    EnemyType gun;
    gun.index = 1;
    gun.name = "gun";
    gun.state = 2;
    gun.hit_points = 125;
    gun.segments.push_back(EnemySegment{2, 0, -20, 0, 0, 0, 0});
    EnemyType pod;
    pod.index = 2;
    pod.name = "pod";
    pod.state = 2;
    pod.hit_points = 100;
    return AisData(AisData::v101(), {base, gun, pod}, std::vector<AmmoType>{},
                   std::vector<AisOp>{}, std::vector<AisAnimBlock>{});
}

void trail_test() {
    PlayerTrail trail;
    CHECK(!trail.ready());
    trail.record(Vec3{1.0f, 0.0f, 0.0f}, 7);
    CHECK(trail.ready());
    CHECK_EQ(0, trail.head());
    CHECK_EQ(0, trail.stamp(PlayerTrail::length - 1));
    CHECK(trail.at(PlayerTrail::length - 1) == (Vec3{1.0f, 0.0f, 0.0f}));

    // Within 5 of the newest: no point.
    trail.record(Vec3{5.0f, 0.0f, 0.0f}, 8);
    CHECK_EQ(0, trail.head());
    trail.record(Vec3{10.0f, 0.0f, 0.0f}, 9);
    trail.record(Vec3{20.0f, 0.0f, 0.0f}, 10);
    CHECK_EQ(2, trail.head());
    CHECK_EQ(10, trail.stamp(2));

    // Point 1 holds stamp 9: one ahead is 2, one back is 0 (stamp 0: none).
    CHECK_EQ(2, trail.ahead(1, 9, 1));
    CHECK_EQ(-1, trail.back(1, 9, 1));
    CHECK_EQ(-1, trail.ahead(1, 8, 1));  // the point was written over
    CHECK_EQ(-1, trail.ahead(2, 10, 1));  // nothing newer

    const SavedTrail saved = trail.save(1.5);
    PlayerTrail back;
    back.restore(saved);
    CHECK(back.ready());
    CHECK_EQ(2, back.head());
    CHECK(back.save(1.5) == saved);

    // A ring of the wrong length is ignored.
    SavedTrail bad = saved;
    bad.stamps.pop_back();
    PlayerTrail none;
    none.restore(bad);
    CHECK(!none.ready());
}

void death_blast_pad_test() {
    // 80 from a raptor's origin (pad 57.5): (75 + 57.5 - 80) * 256 / 75 * 75
    // >> 8 = 52; the soldier's 40 leaves it under S/2.
    CHECK_EQ(52, Enemy::death_blast_damage(80.0f, 57.5f));
    CHECK_EQ(0, Enemy::death_blast_damage(80.0f));
    CHECK_EQ(75, Enemy::death_blast_damage(40.0f));
}

void segment_targets_test() {
    const AisData ais = tower_ais();
    EnemyModels models(nullptr);
    CollisionWorld world;
    WeaponSystem weapons(WeaponTable::shipped(), world);
    Robots robots(ais, models, world, &weapons, 7);
    robots.set_hold_fire(true);
    int lost = 0;
    robots.part_lost = [&lost](Enemy&) { ++lost; };
    Enemy& tower = robots.add(0, air);
    EnemyPart& gun = *tower.root().children[0];
    EnemyPart& pod = *gun.children[0];
    CHECK_EQ(static_cast<std::size_t>(3), tower.segments().size());
    CHECK_EQ(3, weapons.targets().count());

    // 0x129a9d deals every actor its own counter: the root first.
    CHECK_EQ(1, tower.sense_count());
    CHECK_EQ(2, gun.sense_count);
    CHECK_EQ(3, pod.sense_count);

    // A hit on the gun drains it alone and alerts it and its pod.
    gun.take_damage(Damage{50.0f, DamageKind::Direct, gun.centre(), true});
    CHECK(near(75.0f, gun.hp, 1e-4f));
    CHECK(near(200.0f, tower.hp(), 1e-4f));
    CHECK(near(100.0f, pod.hp, 1e-4f));
    CHECK(!tower.alerted());
    CHECK((gun.alerted && pod.alerted));
    CHECK(gun.body() == &tower);

    // At zero it and its pod are shot off; the tower fights on.
    gun.take_damage(Damage{75.0f, DamageKind::Direct, gun.centre(), true});
    CHECK((gun.gone && pod.gone));
    CHECK(!gun.alive());
    CHECK(!tower.dead());
    CHECK_EQ(1, lost);
    CHECK_EQ(1, weapons.targets().count());
    CHECK_EQ(std::uint64_t{6}, tower.gone_bits());

    // Only the root kills it.
    tower.root().take_damage(
        Damage{200.0f, DamageKind::Direct, tower.position(), true});
    CHECK(tower.dead());
    CHECK_EQ(0, weapons.targets().count());
}

void segment_snapshot_test() {
    const AisData ais = tower_ais();
    EnemyModels models(nullptr);
    CollisionWorld world;
    WeaponSystem weapons(WeaponTable::shipped(), world);
    Robots robots(ais, models, world, &weapons, 7);
    robots.set_hold_fire(true);
    Enemy& tower = robots.add(0, air);
    robots.tick(dos_dt, std::nullopt);  // the counters move on from their deal
    tower.root().children[0]->children[0]->take_damage(
        Damage{25.0f, DamageKind::Direct, air, true});
    std::vector<RobotSnapshot> saved = robots.snapshot();
    CHECK(saved[0].parts.has_value());
    CHECK(saved[0].senses.has_value());

    CollisionWorld world2;
    WeaponSystem weapons2(WeaponTable::shipped(), world2);
    Robots again(ais, models, world2, &weapons2, 7);
    Enemy& back = again.add(0, air);
    CHECK(again.restore(saved));
    EnemyPart& pod = *back.root().children[0]->children[0];
    CHECK(near(75.0f, pod.hp, 1e-4f));
    CHECK(pod.alerted);
    CHECK_EQ(tower.root().children[0]->sense_count,
             back.root().children[0]->sense_count);

    // A save from before: every part whole, no look kept.
    saved[0].parts.reset();
    saved[0].senses.reset();
    saved[0].gone = 0;
    CHECK(again.restore(saved));
    CHECK(near(100.0f, pod.hp, 1e-4f));
    CHECK(!pod.alerted);

    // Shot off on an earlier visit: quietly off again, out of the targets.
    again.shoot_off({{Robots::id(back), std::uint64_t{4}}});
    CHECK(pod.gone);
    CHECK(!back.root().children[0]->gone);
    CHECK_EQ(2, weapons2.targets().count());
}

void dormant_test() {
    const AisData ais = tower_ais();
    EnemyModels models(nullptr);
    CollisionWorld world;
    WeaponSystem weapons(WeaponTable::shipped(), world);
    Robots robots(ais, models, world, &weapons, 7);
    robots.set_hold_fire(true);
    Enemy& robot = robots.add(0, Vec3{});
    robot.make_dormant(1000.0f);

    // Unseen and untouchable: no shot, no blast; its segments can be struck
    // (only the root record carries the dormant bit, 0x14300b).
    CHECK(!robot.alive());
    CHECK(!robot.root().alive());
    EnemyPart& gun = *robot.root().children[0];
    CHECK(gun.alive());
    gun.take_damage(Damage{5.0f, DamageKind::Direct, gun.centre(), true});
    CHECK(near(120.0f, gun.hp, 1e-4f));
    robot.take_damage(Damage{1e6f, DamageKind::Direct, Vec3{}, true});
    robots.death_blast_at(robot.position());
    CHECK(near(200.0f, robot.hp(), 1e-4f));
    CHECK(!robot.dead());

    // Out of reach it waits; within sub+2 of his eye it teleports in, alive.
    robots.tick(dos_dt, Vec3{1010.0f, 0.0f, 0.0f});
    CHECK(!robot.alive());
    robots.tick(dos_dt, Vec3{997.0f, 0.0f, 0.0f});  // his eye 999.8 off
    CHECK(robot.alive());
    CHECK(!robot.dead());
    CHECK_EQ(0.0f, robot.dormant_distance());
    bool warp = false;
    for (const auto& e : weapons.effects()) {
        warp = warp || (e.bank == Enemy::trap_effect_bank &&
                        e.kind == EffectKind::Warp);
    }
    CHECK(warp);
}

void drone_bob_test() {
    // The drone (type 2, motion kind 1) sinks up to ~45 under its place and
    // rises back every 2 s (v1.01 0x13cf19).
    EnemyModels models(nullptr);
    CollisionWorld world;
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    robots.set_hold_fire(true);
    Enemy& drone = robots.add(type_of("drone"), air);
    float low = 0.0f;
    float high = 0.0f;
    for (float t = 0.0f; t < 2.0f; t += dt60) {
        drone.tick(dt60, std::nullopt);
        const float dy = drone.root().world.translation().y - drone.position().y;
        low = std::min(low, dy);
        high = std::max(high, dy);
    }
    CHECK((low >= -48.0f && low <= -40.0f));
    CHECK(near(0.0f, high, 0.5f));
}

void hung_turret_test() {
    // hvytrrt (type 22): roll 1024 hangs it upside down.
    EnemyModels models(nullptr);
    CollisionWorld world;
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    Enemy& turret = robots.add(22, Vec3{});
    const Vec3 up =
        turret.root().world.transform_direction(Vec3{0.0f, 1.0f, 0.0f});
    CHECK(up.y < -0.99f);
}

/// A hover follows the soldier's trail round the end of a wall it cannot see
/// past (a point each 5 units he moves; the next within 15).
void hover_trail_test() {
    TriangleGrid wall(quad({200.0f, -500.0f, 0.0f}, {200.0f, -500.0f, 3000.0f},
                           {200.0f, 3000.0f, 3000.0f}, {200.0f, 3000.0f, 0.0f}),
                      256.0f);
    CollisionWorld world;
    world.add(wall);
    EnemyModels models(nullptr);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    robots.set_hold_fire(true);
    Enemy& hover = robots.add(type_of("flencer"), Vec3{});
    const Vec3 path[] = {{0.0f, 0.0f, -500.0f},
                         {400.0f, 0.0f, -500.0f},
                         {400.0f, 0.0f, 500.0f}};
    Vec3 soldier = path[0];
    std::size_t leg = 1;
    for (float t = 0.0f; t < 25.0f; t += dos_dt) {
        if (leg < 3) {
            const Vec3 to = path[leg] - soldier;
            const float step = 200.0f * dos_dt;
            soldier = to.length() <= step ? path[leg++]
                                          : soldier + retroeng::normalize(to) * step;
        }
        robots.tick(dos_dt, soldier);
    }
    CHECK(retroeng::distance(hover.position(), soldier) <= 200.0f);
}

/// DOS's hovers pass through each other: three on one spot stay stacked
/// under CLASSIC; IMPROVED pushes them apart.
void hovers_spread_test(RobotAi ai, bool spread) {
    TriangleGrid floor(big_floor(20000.0f), 256.0f);
    CollisionWorld world;
    world.add(floor);
    EnemyModels models(nullptr);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    robots.set_hold_fire(true);
    robots.set_ai(ai);
    const int type = type_of("flencer");
    const Vec3 spot{0.0f, 150.0f, 0.0f};
    Enemy* hovers[] = {&robots.add(type, spot), &robots.add(type, spot),
                       &robots.add(type, spot)};
    for (float t = 0.0f; t < 4.0f; t += dos_dt) {
        robots.tick(dos_dt, Vec3{0.0f, 0.0f, -1500.0f});
    }

    const float room = hovers[0]->body_size();
    float closest = std::numeric_limits<float>::max();
    for (int i = 0; i < 3; ++i) {
        for (int j = i + 1; j < 3; ++j) {
            closest = std::min(closest, retroeng::distance(hovers[i]->centre(),
                                                           hovers[j]->centre()));
        }
    }
    CHECK((spread ? closest >= room : closest < 1.0f));
}

/// A flying mine indoors (under a ceiling slab) hovers below the ceiling,
/// and once the soldier is in sight it comes for him and goes off (#23).
void mine_under_ceiling_test(RobotAi ai) {
    constexpr float ceiling = 300.0f;
    std::vector<Triangle> tris = big_floor(8000.0f);
    for (const Triangle& t : quad({-8000.0f, ceiling, -8000.0f},
                                  {8000.0f, ceiling, -8000.0f},
                                  {8000.0f, ceiling, 8000.0f},
                                  {-8000.0f, ceiling, 8000.0f})) {
        tris.push_back(t);
    }
    TriangleGrid grid(std::move(tris), 256.0f);
    CollisionWorld world;
    world.add(grid);
    EnemyModels models(nullptr);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    robots.set_hold_fire(true);
    robots.set_ai(ai);
    const Vec3 far{0.0f, 0.0f, -3000.0f};
    Enemy& mine = robots.add(type_of("globe"), Vec3{0.0f, 100.0f, 0.0f});
    bool under = true;
    for (int t = 0; t < 60 * 10; ++t) {
        robots.tick(dt60, far);
        under = under && mine.position().y < ceiling - 20.0f;
    }
    CHECK(under);

    const Vec3 at{mine.position().x, 0.0f, mine.position().z - 800.0f};
    for (int t = 0; t < 60 * 15 && mine.alive(); ++t) {
        robots.tick(dt60, at);
    }
    CHECK(!mine.alive());
}

/// Ticks `robots` with the soldier stepping 10 u back and forth (his trail
/// grows) until `mine` goes off; false when it never does.
bool mine_comes(Robots& robots, const Enemy& mine, const Vec3& at,
                float seconds) {
    for (float t = 0.0f; t < seconds && mine.alive(); t += dt60) {
        const float side = std::fmod(t, 1.0f) < 0.5f ? 0.0f : 10.0f;
        robots.tick(dt60, at + Vec3{side, 0.0f, 0.0f});
    }
    return !mine.alive();
}

/// CLASSIC mine under a low ceiling: its eye is 15 over it and it is a ball of
/// 15 (v1.01 0x13c54f, 0x14b5c5), so a door 100 high lets it see and through
/// (#84).
void mine_low_door_test() {
    constexpr float lintel = 100.0f;
    constexpr float door_z = -300.0f;
    std::vector<Triangle> tris = big_floor(8000.0f);
    for (const Triangle& t : quad({-8000.0f, lintel, door_z},
                                  {8000.0f, lintel, door_z},
                                  {8000.0f, 2000.0f, door_z},
                                  {-8000.0f, 2000.0f, door_z})) {
        tris.push_back(t);
    }
    TriangleGrid grid(std::move(tris), 256.0f);
    CollisionWorld world;
    world.add(grid);
    EnemyModels models(nullptr);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    Enemy& mine = robots.add(type_of("globe"), Vec3{0.0f, 60.0f, 0.0f});
    CHECK(mine_comes(robots, mine, Vec3{0.0f, 0.0f, -800.0f}, 15.0f));
}

/// CLASSIC mine: a free step takes the point 2 newer (v1.01 0x137720), so it
/// flies at him and not all his way after him (#84).
void mine_cuts_trail_test() {
    TriangleGrid floor(big_floor(8000.0f), 256.0f);
    CollisionWorld world;
    world.add(floor);
    EnemyModels models(nullptr);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    Enemy& mine = robots.add(type_of("globe"), Vec3{0.0f, 60.0f, 0.0f});
    // He runs 250 right, then back past his start to 100 left of it, and
    // stands: 800 to fly (6.7 s), 600 of trail more (5 s).
    constexpr float run = 200.0f;
    float x = 0.0f;
    float side = 1.0f;
    for (float t = 0.0f; t < 8.5f && mine.alive(); t += dt60) {
        side = x >= 250.0f ? -1.0f : side;
        x = std::max(x + side * run * dt60, -100.0f);
        robots.tick(dt60, Vec3{x, 0.0f, -800.0f});
    }
    CHECK(!mine.alive());
}

/// Drones against a soldier who walks up and down: IMPROVED shoot about
/// as often as CLASSIC and come down to him (#82).
int drone_shots(RobotAi ai, int count) {
    TriangleGrid floor(big_floor(20000.0f), 256.0f);
    CollisionWorld world;
    world.add(floor);
    EnemyModels models(nullptr);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    robots.set_ai(ai);
    for (int i = 0; i < count; ++i) {
        robots.add(type_of("drone"), Vec3{250.0f * static_cast<float>(i), 60.0f, 0.0f});
    }
    for (float t = 0.0f; t < 40.0f; t += dt60) {
        robots.tick(dt60, Vec3{100.0f * std::sin(t), 0.0f, -900.0f});
    }

    int shots = 0;
    for (const auto& r : robots.all()) {
        shots += r->shots_fired();
    }
    return shots;
}

void drones_attack_test() {
    for (const int count : {1, 3, 8}) {
        const int classic = drone_shots(RobotAi::Classic, count);
        const int improved = drone_shots(RobotAi::Improved, count);
        CHECK(improved * 2 >= classic);
    }
}

// ---------------------------------------------------------------- hull

PlayerActions actions() {
    PlayerActions a;
    a.forward = 0;
    a.back = 1;
    a.left = 2;
    a.right = 3;
    a.run = 4;
    a.jump = 5;
    a.crouch = 6;
    return a;
}

/// DOS strikes the jeep through four spheres of 50 in the car's frame, the
/// HK through one of 80 at the eye.
void hull_spheres_test() {
    TriangleGrid grid(big_floor(4000.0f), 256.0f);
    CollisionWorld world;
    world.add(grid);
    const auto struck = [](const Hull& hull, Vec3 through, Vec3 dir) {
        float d = 0.0f;
        return hull.ray(through - dir * 600.0f, dir, 2000.0f, d);
    };

    {
        PlayerController body(world);
        body.spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);
        VehicleController car(world, body);
        car.enter(VehicleMode::Jeep);
        for (int i = 0; i < 30; ++i) {
            car.step(body, TickInput{}, dt60, actions());
        }
        const Hull hull(car, nullptr);
        const Vec3 at = body.position;
        CHECK(struck(hull, at + Vec3{0.0f, 56.0f, -120.0f}, Vec3::unit_x()));
        CHECK(!struck(hull, at + Vec3{-40.0f, 71.0f, 0.0f}, -Vec3::unit_z()));
        car.car_yaw = 3.14159265f / 2.0f;  // the nose to -X
        CHECK(!struck(hull, at + Vec3{0.0f, 56.0f, -120.0f}, Vec3::unit_x()));
        CHECK(struck(hull, at + Vec3{-120.0f, 56.0f, 0.0f}, -Vec3::unit_z()));
    }

    {
        PlayerController body(world);
        body.spawn(Vec3{0.0f, 300.0f, 0.0f}, 0.0f);
        VehicleController car(world, body);
        car.enter(VehicleMode::Hk);
        const Hull hull(car, nullptr);
        const Vec3 eye = body.eye_position();
        CHECK(struck(hull, eye + Vec3{0.0f, 0.0f, 75.0f}, Vec3::unit_x()));
        CHECK(!struck(hull, eye + Vec3{0.0f, 0.0f, 95.0f}, Vec3::unit_x()));
    }
}

// ---------------------------------------------------------------- data

struct DataRig {
    explicit DataRig(const GameData& data)
        : models(&data),
          weapons(WeaponTable::shipped(), world),
          robots(*GameTables::ais(), models, world, &weapons, 7) {
        robots.set_hold_fire(true);
    }

    EnemyModels models;
    CollisionWorld world;
    WeaponSystem weapons;
    Robots robots;
};

/// A ray from far out, sideways from the root, at the segment's origin.
std::pair<Vec3, Vec3> aim_at(Enemy& robot, EnemyPart& part) {
    const Vec3 to = part.world.translation();
    Vec3 out = to - robot.root().world.translation();
    out.y = 0.0f;
    const Vec3 dir = -retroeng::normalize(out);
    return {to - dir * 600.0f, dir};
}

constexpr int heavy_turret = 22;  // hvytrrt 200 -> two hvyplsm 125
constexpr int gun_tower = 13;     // guntwr1 400 -> hvytrrt2 200 -> hmslpodr 125

void data_segment_shots(const GameData& data) {
    {
        DataRig rig(data);
        Enemy& robot = rig.robots.add(heavy_turret, air);
        EnemyPart& gun = *robot.root().children[0];
        const auto [from, dir] = aim_at(robot, gun);
        float d = 0.0f;
        Damageable* hit =
            rig.weapons.targets().ray_spheres(from, dir, 2000.0f, d);
        CHECK(hit == &gun);
        if (hit != nullptr) {
            hit->take_damage(Damage{50.0f, DamageKind::Direct, from, true});
        }
        CHECK(near(75.0f, gun.hp, 1e-4f));
        CHECK(near(200.0f, robot.hp(), 1e-4f));
        CHECK(near(125.0f, robot.root().children[1]->hp, 1e-4f));
    }

    {
        // Shot off: one wreck part, and a second shot passes where it was.
        DataRig rig(data);
        Enemy& robot = rig.robots.add(heavy_turret, air);
        EnemyPart& gun = *robot.root().children[0];
        gun.take_damage(
            Damage{125.0f, DamageKind::Direct, gun.world.translation(), true});
        CHECK(gun.gone);
        CHECK(!robot.dead());
        CHECK_EQ(1, rig.robots.wreckage().count());
        const auto [from, dir] = aim_at(robot, gun);
        float d = 0.0f;
        CHECK(rig.weapons.targets().ray_spheres(from, dir, 2000.0f, d) != &gun);
    }

    {
        // The head shot off takes its pod and spares the tower.
        DataRig rig(data);
        Enemy& robot = rig.robots.add(gun_tower, air);
        EnemyPart& head = *robot.root().children[0];
        EnemyPart& pod = *head.children[0];
        head.take_damage(
            Damage{200.0f, DamageKind::Direct, head.world.translation(), true});
        CHECK((head.gone && pod.gone && !robot.dead()));
        CHECK(near(400.0f, robot.hp(), 1e-4f));
        const std::vector<Damageable*> left = rig.weapons.targets().all();
        CHECK((left.size() == 1 && left[0] == &robot.root()));
    }

    {
        // A blast strikes each segment by its own distance and pad.
        DataRig rig(data);
        Enemy& robot = rig.robots.add(heavy_turret, air);
        const std::vector<EnemyPart*> parts = robot.segments();
        const Vec3 at = parts[1]->world.translation() + Vec3{0.0f, 0.0f, 30.0f};
        constexpr float strength = 80.0f;
        std::vector<float> expected;
        for (EnemyPart* p : parts) {
            expected.push_back(
                p->hp - Blast::damage(strength,
                                      retroeng::distance(p->blast_origin(), at),
                                      p->blast_pad()));
        }
        rig.weapons.blast_at(at, strength);
        for (std::size_t i = 0; i < parts.size(); ++i) {
            CHECK(near(expected[i], parts[i]->hp, 1e-3f));
        }
        CHECK(parts[1]->hp < parts[2]->hp);
    }

    {
        // Issue #47: a shot just over the small drone misses it.
        DataRig rig(data);
        Enemy& drone = rig.robots.add(2, air);
        if (drone.root().model != nullptr) {
            const float y = drone.root().world.translation().y +
                            drone.root().model->bounds.max.y + 8.0f;
            const Vec3 start{-600.0f, y, drone.position().z};
            float d = 0.0f;
            CHECK(DamageTargets::ray_sphere(start, Vec3::unit_x(), drone.centre(),
                                            drone.radius(), d));
            CHECK(rig.weapons.targets().ray_spheres(start, Vec3::unit_x(),
                                                    2000.0f, d) == nullptr);
            const Vec3 level{start.x, drone.root().world.translation().y,
                             start.z};
            CHECK(rig.weapons.targets().ray_spheres(level, Vec3::unit_x(),
                                                    2000.0f, d) == &drone.root());
        }
    }
}

/// Every triangle of the drawn frame, no quick reject.
bool brute(const EnemyPart& part, Vec3 from, Vec3 dir) {
    retroeng::Mat4 inverse = retroeng::Mat4::identity();
    part.world.try_invert(inverse);
    const Vec3 o = inverse.transform_point(from);
    const Vec3 d = inverse.transform_direction(dir);
    const skynet::formats::Model3D& model = *part.model->model;
    const auto& verts = model.frames()[static_cast<std::size_t>(part.frame)];
    for (const skynet::formats::ModelFace& face : model.faces()) {
        for (const auto& c : skynet::formats::Model3D::triangle_fan(face)) {
            Vec3 p[3];
            for (int k = 0; k < 3; ++k) {
                const auto v = skynet::formats::Model3D::to_y_up(
                    verts[static_cast<std::size_t>(
                        face.indices[static_cast<std::size_t>(c[k])])]);
                p[k] = Vec3{v.x, v.y, v.z};
            }
            float t = 0.0f;
            if (retroeng::physics::intersect::ray(o, d, Triangle{p[0], p[1], p[2], -1},
                                                  t) &&
                t <= 1000.0f) {
                return true;
            }
        }
    }
    return false;
}

/// A segment whose frame reaches past its frame-0 box: a shot grazing that
/// reach strikes it.
void data_drawn_frame(const GameData& data) {
    DataRig rig(data);
    const auto& types = GameTables::ais()->types();
    int found = 0;
    for (std::size_t type = 0; type < types.size(); ++type) {
        Enemy& robot = rig.robots.add(
            static_cast<int>(type),
            air + Vec3{static_cast<float>(type) * 2000.0f, 0.0f, 0.0f});
        for (EnemyPart* part : robot.segments()) {
            if (part->model == nullptr || part->model->model == nullptr) {
                continue;
            }

            const auto& m = *part->model;
            const Vec3 centre = (m.bounds.min + m.bounds.max) * 0.5f;
            const float rest = (m.bounds.max - m.bounds.min).length() * 0.5f;
            for (int f = 1; f < m.frames && f < static_cast<int>(m.tips.size());
                 ++f) {
                const Vec3 tip = m.tips[static_cast<std::size_t>(f)];
                if (retroeng::distance(tip, centre) < rest + 20.0f) {
                    continue;
                }

                part->frame = f;
                const Vec3 radial = retroeng::normalize(tip);
                const Vec3 across = retroeng::normalize(retroeng::cross(
                    radial, std::fabs(radial.y) < 0.9f ? Vec3::unit_y()
                                                       : Vec3::unit_x()));
                int hits = 0;
                for (int k = 0; k < 8; ++k) {
                    const Vec3 at = tip * (0.9f + 0.01f * static_cast<float>(k));
                    const Vec3 dir = part->world.transform_direction(across);
                    const Vec3 from = part->world.transform_point(at) - dir * 300.0f;
                    const bool want = brute(*part, from, dir);
                    float d = 0.0f;
                    hits += want ? 1 : 0;
                    CHECK_EQ(want, part->ray(from, dir, 1000.0f, d));
                }
                found += hits > 0 ? 1 : 0;
            }
            part->frame = 0;
        }
    }
    CHECK(found > 0);
}

/// A turret's guns fire by the DOS roll: rate of 1024 a frame at 35 frames a
/// second, bolts at |speed| u/s.
void data_fire_roll(const GameData& data) {
    EnemyModels models(&data);
    CollisionWorld world;
    WeaponSystem weapons(WeaponTable::load(data), world);
    Robots robots(*GameTables::ais(), models, world, &weapons, 1);
    robots.set_difficulty(skynet::enemies::Difficulty::high);
    Enemy& turret = robots.add(type_of("hvytrrt"), Vec3{});
    constexpr float seconds = 20.0f;
    const Vec3 feet{0.0f, 0.0f, -600.0f};
    for (float t = 0.0f; t < seconds; t += dt60) {
        robots.tick(dt60, feet);
    }

    float expected = 0.0f;
    for (EnemyPart* p : turret.segments()) {
        if (const AisFire* f = p->fire()) {
            expected += seconds * 35.0f * static_cast<float>(f->rate) / 1024.0f;
        }
    }
    CHECK(static_cast<float>(turret.shots_fired()) >= expected * 0.8f);
    CHECK(static_cast<float>(turret.shots_fired()) <= expected * 1.2f);
    CHECK((!weapons.projectiles().empty() &&
           near(800.0f, weapons.projectiles()[0].velocity.length(), 0.5f)));
}

/// The robot set's surface gathers its column once: the long ray's answer,
/// bit for bit.
void data_surface_at(const GameData& data, const skynet::formats::MapFile& map,
                     CollisionWorld& world) {
    EnemyModels models(&data);
    Robots robots(*GameTables::ais(), models, world, nullptr, 7);
    robots.populate(map);
    if (robots.all().empty()) {
        return;
    }

    Enemy& robot = *robots.all()[0];
    const Vec3 centre = robot.position();
    int hits = 0;
    bool same = true;
    for (float x = -3000.0f; x <= 3000.0f; x += 137.0f) {
        for (float z = -3000.0f; z <= 3000.0f; z += 137.0f) {
            for (float y : {-500.0f, 0.0f, 300.0f, 2000.0f}) {
                const Vec3 at = centre + Vec3{x, y, z};
                retroeng::physics::Hit h;
                const bool hit = world.raycast(at + Vec3{0.0f, 6000.0f, 0.0f},
                                               -Vec3::unit_y(), 26000.0f, h);
                const float want = hit ? h.point.y : at.y;
                hits += hit ? 1 : 0;
                same = same && want == robot.surface_at(at);
            }
        }
    }
    CHECK(same);
    CHECK(hits > 1000);
}

/// A death blast 80 over a raptor's origin pads by its radius: 52.
void data_raptor_blast(const GameData& data,
                       const skynet::formats::MapFile& map,
                       CollisionWorld& world) {
    EnemyModels models(&data);
    WeaponSystem weapons(WeaponTable::load(data), world);
    Robots robots(*GameTables::ais(), models, world, &weapons, 7);
    robots.populate(map);
    for (const auto& r : robots.all()) {
        if (r->name() != "raptor") {
            continue;
        }

        CHECK(near(57.5f, r->blast_pad(), 0.1f));
        const float hp = r->hp();
        robots.death_blast_at(r->position() + Vec3{0.0f, 80.0f, 0.0f});
        CHECK(near(hp - 52.0f, r->hp(), 0.5f));
        return;
    }
    CHECK(false);  // no raptor on MAP.210
}

/// Robots block the soldier by their meshes; dead and hidden ones do not.
struct WallRig {
    explicit WallRig(const GameData& data, std::vector<Triangle> extra = {})
        : grid(with_floor(std::move(extra)), 256.0f),
          models(&data),
          robots(*GameTables::ais(), models, robot_world, nullptr, 7),
          colliders([this] { return &robots; }),
          player(player_world) {
        robot_world.add(grid);
        player_world.add(grid);
        player_world.add(colliders);
        player.spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);
        walk(0.5f, -1);
    }

    static std::vector<Triangle> with_floor(std::vector<Triangle> extra) {
        std::vector<Triangle> all = big_floor(4000.0f);
        all.insert(all.end(), extra.begin(), extra.end());
        return all;
    }

    void walk(float seconds, int action) {
        TickInput tick;
        if (action >= 0) {
            tick.down = TickInput::bit(action);
        }
        for (float t = 0.0f; t < seconds; t += dos_dt) {
            player.position = colliders.free(player.body(), player.position,
                                             player_world);
            player.step(tick, dos_dt, actions());
        }
    }

    Enemy& place(const std::string& name, float bottom, float z = -400.0f) {
        Enemy& r = robots.add(type_of(name), Vec3{});
        const float low = r.bounds_centre().y - r.body_height() * 0.5f;
        r.set_position(Vec3{0.0f, bottom - low, z});
        r.update_transforms();
        return r;
    }

    bool inside_robot() {
        CollisionWorld alone;
        alone.add(colliders);
        return alone.overlaps(player.body(), player.position);
    }

    TriangleGrid grid;
    CollisionWorld robot_world;
    CollisionWorld player_world;
    EnemyModels models;
    Robots robots;
    RobotColliders colliders;
    PlayerController player;
};

void data_robot_walls(const GameData& data) {
    {
        // A cargo truck: too wide to slide round, too high to climb.
        WallRig rig(data);
        Enemy& truck = rig.place("boxtrck", 0.0f);
        rig.walk(4.0f, actions().forward);
        CHECK(rig.player.position.z > truck.position().z);
        CHECK(rig.player.position.z < -150.0f);
        CHECK(!rig.inside_robot());

        // The robots' own world stays robot-free.
        const Vec3 eye{0.0f, 40.0f, 0.0f};
        const Vec3 dir = retroeng::normalize(
            Vec3{truck.position().x, 40.0f, truck.position().z} - eye);
        retroeng::physics::Hit hit;
        CHECK(rig.player_world.raycast(eye, dir, 1000.0f, hit));
        CHECK(!rig.robot_world.raycast(eye, dir, 1000.0f, hit));
    }

    {
        // An HK above the head lets him pass; one at body height blocks.
        WallRig high(data);
        high.place("hk_ftr", PlayerController::body_height + 40.0f);
        high.walk(4.0f, actions().forward);
        CHECK(high.player.position.z < -800.0f);
        WallRig low(data);
        low.place("hk_ftr", 20.0f);
        low.walk(4.0f, actions().forward);
        CHECK(low.player.position.z > -600.0f);
    }

    for (int kind = 0; kind < 3; ++kind) {
        // Dead, hidden and ridden (a flying path machine) robots do not.
        WallRig rig(data);
        Enemy& r = rig.place(kind == 2 ? "hk_ftr" : "hvytnk",
                             kind == 2 ? 20.0f : 0.0f);
        if (kind == 0) {
            r.die();
        } else if (kind == 1) {
            r.hide_until_spawned();
        } else {
            r.set_on_path(true);
        }
        rig.walk(4.0f, actions().forward);
        CHECK(rig.player.position.z < -800.0f);
    }

    {
        // A truck driving into him against a wall does not seal him in.
        constexpr float wall_x = 60.0f;
        WallRig rig(data, quad({wall_x, -10.0f, 2000.0f},
                               {wall_x, -10.0f, -2000.0f},
                               {wall_x, 400.0f, -2000.0f},
                               {wall_x, 400.0f, 2000.0f}));
        Enemy& truck = rig.place("boxtrck", 0.0f, 0.0f);
        truck.set_position(Vec3{-600.0f, truck.position().y, truck.position().z});
        bool clear = true;
        for (float t = 0.0f; t < 6.0f; t += dos_dt) {
            if (truck.position().x < wall_x) {
                truck.set_position(truck.position() +
                                   Vec3{160.0f * dos_dt, 0.0f, 0.0f});
                truck.update_transforms();
            }
            rig.walk(dos_dt, -1);
            clear = clear && rig.player.position.x <
                                 wall_x - PlayerController::body_radius + 1.0f;
        }
        CHECK(clear);
        rig.walk(4.0f, actions().forward);
        CHECK(!rig.inside_robot());
        rig.walk(4.0f, actions().back);
        CHECK(rig.player.position.z < truck.position().z);
        CHECK(!rig.inside_robot());
    }
}

/// The nearest drawn triangle's world normal along a ray, facing it.
std::optional<Vec3> brute_normal(const EnemyPart& part, Vec3 from, Vec3 dir) {
    const skynet::formats::Model3D& model = *part.model->model;
    const auto& verts = model.frames()[static_cast<std::size_t>(part.frame)];
    float best = 3.0e38f;
    std::optional<Vec3> normal;
    for (const skynet::formats::ModelFace& face : model.faces()) {
        for (const auto& c : skynet::formats::Model3D::triangle_fan(face)) {
            Vec3 p[3];
            for (int k = 0; k < 3; ++k) {
                const auto v = skynet::formats::Model3D::to_y_up(
                    verts[static_cast<std::size_t>(
                        face.indices[static_cast<std::size_t>(c[k])])]);
                p[k] = part.world.transform_point(Vec3{v.x, v.y, v.z});
            }
            float t = 0.0f;
            if (retroeng::physics::intersect::ray(
                    from, dir, Triangle{p[0], p[1], p[2], -1}, t) &&
                t < best) {
                best = t;
                Vec3 n = retroeng::normalize(
                    retroeng::cross(p[1] - p[0], p[2] - p[0]));
                normal = retroeng::dot(n, dir) > 0.0f ? -n : n;
            }
        }
    }
    return normal;
}

/// Issue #99: DOS throws a shot's impact pieces off the struck polygon's
/// normal (FUN_0012311f 0x123526, [edi+0x14]) on a robot as on a wall; the
/// port bounced them straight back along the shot.
void data_struck_face_normal(const GameData& data) {
    constexpr int hk_bomber = 5;
    DataRig rig(data);
    Enemy& robot = rig.robots.add(hk_bomber, air);
    EnemyPart& hull = robot.root();
    REQUIRE(hull.model != nullptr);
    int checked = 0;
    for (int k = 0; k < 8; ++k) {
        const float angle = 0.4f + 0.7f * static_cast<float>(k);
        const Vec3 dir = retroeng::normalize(
            Vec3{std::cos(angle), -0.3f, std::sin(angle)});
        const Vec3 from = hull.world.translation() - dir * 1500.0f;
        float d = 0.0f;
        const std::optional<Vec3> want = brute_normal(hull, from, dir);
        if (!want || !hull.ray(from, dir, 3000.0f, d)) {
            continue;
        }

        ++checked;
        const Vec3 got = hull.hit_normal(from, dir, 3000.0f);
        CHECK(retroeng::dot(*want, got) > 0.999f);
    }
    CHECK(checked > 0);
}

void data_tests() {
    const std::unique_ptr<GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    data_segment_shots(*data);
    data_drawn_frame(*data);
    data_struck_face_normal(*data);
    data_fire_roll(*data);
    data_robot_walls(*data);

    const std::optional<skynet::formats::MapFile> map = data->load_map(210);
    if (!map) {
        return;
    }
    const std::optional<skynet::formats::WldTerrain> wld = data->load_wld(210);
    auto level = LevelCollision::build(*data, *map, wld ? &*wld : nullptr);
    data_surface_at(*data, *map, *level.world);
    data_raptor_blast(*data, *map, *level.world);
}

}  // namespace

TEST_SUITE("robot_parts") {

TEST_CASE("robot_parts: trail test") {
    trail_test();
}

TEST_CASE("robot_parts: death blast pad test") {
    death_blast_pad_test();
}

TEST_CASE("robot_parts: segment targets test") {
    segment_targets_test();
}

TEST_CASE("robot_parts: segment snapshot test") {
    segment_snapshot_test();
}

TEST_CASE("robot_parts: dormant test") {
    dormant_test();
}

TEST_CASE("robot_parts: drone bob test") {
    drone_bob_test();
}

TEST_CASE("robot_parts: hung turret test") {
    hung_turret_test();
}

TEST_CASE("robot_parts: hover trail test") {
    hover_trail_test();
}

TEST_CASE("robot_parts: more") {
    hovers_spread_test(RobotAi::Classic, false);
    hovers_spread_test(RobotAi::Improved, true);
    mine_under_ceiling_test(RobotAi::Classic);
    mine_under_ceiling_test(RobotAi::Improved);
    mine_low_door_test();
    mine_cuts_trail_test();
    drones_attack_test();
    hull_spheres_test();
    data_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
