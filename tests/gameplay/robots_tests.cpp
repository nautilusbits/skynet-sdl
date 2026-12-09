#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/ais_data.h"
#include "formats/map_file.h"
#include "formats/game_data.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robot_pose.h"
#include "gameplay/enemies/robots.h"
#include "assets/texture_store.h"
#include "gameplay/weapons/damage.h"

namespace skynet_tests {

using skynet::formats::AisAnimBlock;
using skynet::formats::AisData;
using skynet::formats::AmmoType;
using skynet::formats::AisOp;
using skynet::formats::EnemyType;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;
using skynet::Damage;
using skynet::DamageKind;
using skynet::enemies::Enemy;
using skynet::enemies::EnemyModels;
using skynet::enemies::RobotLooks;
using skynet::enemies::RobotRig;
using skynet::enemies::RobotShot;
using skynet::enemies::RobotSnapshot;
using skynet::enemies::Robots;
using retroeng::physics::CollisionWorld;
using retroeng::physics::TriangleGrid;

namespace {

constexpr float dt = 1.0f / 60.0f;

bool near(float expected, float actual, float tolerance = 1e-3f) {
    return std::fabs(expected - actual) <= tolerance;
}

TriangleGrid floor_grid(float y) {
    constexpr float half = 100000.0f;
    std::vector<retroeng::physics::Triangle> triangles;
    triangles.push_back(
        {{-half, y, -half}, {half, y, -half}, {half, y, half}, -1});
    triangles.push_back(
        {{-half, y, -half}, {half, y, half}, {-half, y, half}, -1});
    return TriangleGrid(std::move(triangles));
}

/// A robot type. `stand` goes into record[6] (the DOS stand height); a
/// negative value stands the robot below the surface. `death_spec` is
/// record[4]; -1 leaves the record empty.
EnemyType test_type(int index, int state, int hit_points, int stand = 0,
                    int death_spec = -1) {
    EnemyType type;
    type.index = index;
    type.name = "walker";
    type.model_file = "walker.3d";
    type.state = state;
    type.hit_points = hit_points;
    if (death_spec >= 0) {
        type.record = {0, 0, 0, 0, static_cast<std::uint32_t>(death_spec), 0,
                       static_cast<std::uint32_t>(stand)};
    }
    return type;
}

AisData test_ais(std::vector<EnemyType> types) {
    return AisData(AisData::v101(), std::move(types),
                   std::vector<AmmoType>{}, std::vector<AisOp>{},
                   std::vector<AisAnimBlock>{});
}

/// A 2 x 1 map with no entities: the base `MapFile::with` builds on.
Bytes empty_map() {
    Bytes bytes;
    bytes.u32(0).u32(2).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.pad_to(MapFile::defaults_head_offset)
        .u32(0)
        .zeros(4)
        .u32(2);
    bytes.pad_to(MapFile::grid_offset).u32(0).u32(0);
    return bytes;
}

/// An enemy-start marker of type 2, carrying `enemy` in sub+10.
MapEntity marker_entity(int offset, int enemy, int x, int y, int z,
                        int param8 = 0, int state_byte = 0) {
    MapEntity entity;
    entity.file_offset = offset;
    entity.flags = 3;  // variant 3: a sprite or a placement marker
    entity.sprite_index = (MapFile::marker_bank << 7) | 2;
    entity.marker_type = 2;
    entity.enemy_type = enemy;
    entity.x = x;
    entity.y = y;
    entity.z = z;
    entity.param8 = param8;
    entity.state_byte = state_byte;
    return entity;
}

/// A non-marker sprite whose chain fires with act 0xF3.
MapEntity spawn_entity(int offset, int type, int x, int y, int z) {
    MapEntity entity;
    entity.file_offset = offset;
    entity.flags = 3;
    entity.sprite_index = 5;
    entity.act_type = 0xF3;
    entity.param16 = type;
    entity.x = x;
    entity.y = y;
    entity.z = z;
    return entity;
}

void robots_add_and_stand_test() {
    CollisionWorld world;
    TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);
    EnemyModels models(nullptr);
    const AisData ais =
        test_ais({test_type(0, 7, 50, 30, 0), test_type(1, 7, 50, -20, 0),
                  test_type(2, 7, 50, 0, 0)});
    Robots robots(ais, models, world);

    // The perception counters go round 1, 2, 3, 0.
    CHECK_EQ(1, robots.next_sense_phase());
    CHECK_EQ(2, robots.next_sense_phase());
    CHECK_EQ(3, robots.next_sense_phase());
    CHECK_EQ(0, robots.next_sense_phase());
    CHECK_EQ(1, robots.next_sense_phase());

    // A positive stand height lifts the marker over the surface (+2 for its
    // signs, FUN_0012a52c).
    Enemy& raised = robots.add(0, retroeng::Vec3{0.0f, 20.0f, 0.0f}, 0.0f,
                               0x100);
    CHECK(near(32.0f, raised.position().y));
    CHECK_EQ(0x100, raised.marker_offset());
    CHECK(near(0.0f, robots.stand_surface(retroeng::Vec3{0.0f, 20.0f, 0.0f})));

    // A negative one sinks it.
    Enemy& sunk = robots.add(1, retroeng::Vec3{0.0f, 20.0f, 0.0f});
    CHECK(near(-22.0f, sunk.position().y));

    // Out of the stand window (0x50) nothing moves, and a type with no stand
    // height keeps the marker's own Y.
    Enemy& high = robots.add(0, retroeng::Vec3{0.0f, 500.0f, 0.0f});
    CHECK(near(500.0f, high.position().y));
    Enemy& kept = robots.add(2, retroeng::Vec3{0.0f, 20.0f, 0.0f});
    CHECK(near(20.0f, kept.position().y));

    CHECK_EQ(4, static_cast<int>(robots.all().size()));
    CHECK_EQ(4, static_cast<int>(robots.active().size()));
}

void robots_populate_test() {
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais({test_type(0, 7, 50)});
    Robots robots(ais, models, world);

    const Bytes bytes = empty_map();
    const std::optional<MapFile> parsed = MapFile::parse(bytes);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }

    const MapEntity marker = marker_entity(0x3000, 0, 100, 50, 200, 9, 4);
    const MapEntity spawn = spawn_entity(0x4000, 0, 10, -20, 30);
    const MapFile map = parsed->with({marker, spawn});
    robots.populate(map);

    CHECK_EQ(2, static_cast<int>(robots.all().size()));
    if (robots.all().size() != 2) {
        return;
    }

    // A start marker: DOS's 0x10 lift, negated Y and Z, its act and state.
    Enemy& start = *robots.all()[0];
    CHECK(near(100.0f, start.position().x));
    CHECK(near(-66.0f, start.position().y));
    CHECK(near(-200.0f, start.position().z));
    CHECK_EQ(0x3000, start.marker_offset());
    CHECK_EQ(-1, start.spawn_source());
    CHECK_EQ(9, start.death_act());
    CHECK_EQ(4, start.death_state());
    CHECK(start.alive());

    // An 0xF3 spawn sprite: at its own Y, hidden until its chain fires.
    Enemy& sprite = *robots.all()[1];
    CHECK(near(10.0f, sprite.position().x));
    CHECK(near(20.0f, sprite.position().y));
    CHECK(near(-30.0f, sprite.position().z));
    CHECK_EQ(0x4000, sprite.marker_offset());
    CHECK_EQ(0x4000, sprite.spawn_source());
    CHECK(sprite.hidden());
    CHECK(!sprite.alive());
    CHECK_EQ(1, static_cast<int>(robots.active().size()));

    CHECK(robots.spawn(0x4000));
    CHECK(sprite.alive());
    CHECK(!sprite.hidden());
    CHECK(!robots.spawn(0x4000));  // already out
    CHECK(!robots.spawn(0x9999));
    CHECK_EQ(2, static_cast<int>(robots.active().size()));

    // Destroyed on an earlier visit: gone without a blast or a target.
    robots.retire({0x3000});
    CHECK(start.dead());
    robots.retire({0x3000});  // a second pass is quiet
    CHECK_EQ(1, static_cast<int>(robots.active().size()));
    CHECK_EQ(0, robots.pending_blasts());
}

void robots_spawn_cap_test() {
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais({test_type(0, 7, 50)});
    Robots robots(ais, models, world);

    const Bytes bytes = empty_map();
    const std::optional<MapFile> parsed = MapFile::parse(bytes);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }

    std::vector<MapEntity> entities;
    for (int i = 0; i < 55; ++i) {
        entities.push_back(spawn_entity(0x4000 + i * 0x10, 0, i, 0, 0));
    }
    const MapFile map = parsed->with(entities);
    robots.populate(map);
    // SpawnEnemiesInit builds at most 50.
    CHECK_EQ(Robots::max_spawns, static_cast<int>(robots.all().size()));
    CHECK(robots.spawn(0x4000));
    CHECK(robots.spawn(0x4000 + 49 * 0x10));
    CHECK(!robots.spawn(0x4000 + 54 * 0x10));
}

void robots_snapshot_restore_test() {
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais({test_type(0, 7, 50)});
    Robots robots(ais, models, world);
    Enemy& a = robots.add(0, retroeng::Vec3{1.0f, 2.0f, 3.0f}, 0.0f, 0x100);
    Enemy& b = robots.add(0, retroeng::Vec3{4.0f, 5.0f, 6.0f}, 0.0f, 0x200);

    a.set_position(retroeng::Vec3{9.0f, 9.0f, 9.0f});
    a.set_yaw(1.5f);
    const std::vector<RobotSnapshot> saved = robots.snapshot();
    CHECK_EQ(2, static_cast<int>(saved.size()));
    CHECK_EQ(0x100, saved[0].marker_offset);
    CHECK_EQ(0x200, saved[1].marker_offset);

    a.set_position(retroeng::Vec3::zero());
    a.set_yaw(0.0f);
    CHECK(robots.restore(saved));
    CHECK(near(9.0f, a.position().x));
    CHECK(near(1.5f, a.yaw()));

    // A list of the wrong length or one from another map is refused.
    CHECK(!robots.restore(std::vector<RobotSnapshot>{saved[0]}));
    std::vector<RobotSnapshot> other = saved;
    other[0].marker_offset = 0x300;
    CHECK(!robots.restore(other));

    // A robot saved dead comes back dead; the blast it had in flight is
    // dropped with the restore.
    std::vector<RobotSnapshot> dead = saved;
    dead[1].dead = true;
    CHECK(robots.restore(dead));
    CHECK(b.dead());
    CHECK_EQ(0, robots.pending_blasts());
    CHECK_EQ(1, static_cast<int>(robots.active().size()));

    // Leaving the map takes the robots off the weapons' targets.
    robots.detach();
    CHECK_EQ(0, robots.wreckage().count());
}

void robots_tick_window_test() {
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais({test_type(0, 7, 50)});
    Robots robots(ais, models, world);
    robots.add(0, retroeng::Vec3::zero(), 0.0f, 0x100);
    robots.add(0, retroeng::Vec3{30.0f * 1024.0f, 0.0f, 0.0f}, 0.0f, 0x200);

    // The very first tick runs every robot once (DOS builds each marker's
    // robot with one run).
    robots.tick(dt, retroeng::Vec3::zero());
    CHECK_EQ(2, robots.ticked());
    CHECK(robots.window_centre().has_value());

    // Then only DOS's 5x5 cells round the soldier.
    robots.tick(dt, retroeng::Vec3::zero());
    CHECK_EQ(1, robots.ticked());
    robots.tick(dt, std::nullopt);
    CHECK_EQ(1, robots.ticked());
    CHECK(near(0.0f, robots.window_centre()->x));

    // The window follows the soldier.
    robots.tick(dt, retroeng::Vec3{30.0f * 1024.0f, 0.0f, 0.0f});
    CHECK_EQ(1, robots.ticked());

    // A robot on a path is not ticked as an actor: its machine poses it.
    robots.all()[1]->set_on_path(true);
    robots.tick(dt, retroeng::Vec3{30.0f * 1024.0f, 0.0f, 0.0f});
    CHECK_EQ(0, robots.ticked());
}

void robots_death_blast_test() {
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais(
        {test_type(0, 7, 100, 0, 1), test_type(1, 7, 100, 0, 0)});
    Robots robots(ais, models, world);

    // Death spec 1: the robot's own explosion and the blast 0.375 s later.
    Enemy& boomer = robots.add(0, retroeng::Vec3{0.0f, 0.0f, 0.0f}, 0.0f,
                               0x100);
    boomer.take_damage(Damage{500.0f, DamageKind::Direct,
                              retroeng::Vec3::zero(), false});
    CHECK(boomer.dead());
    CHECK_EQ(1, robots.pending_blasts());
    CHECK_EQ(0, static_cast<int>(robots.active().size()));

    robots.tick(dt, std::nullopt);
    CHECK_EQ(1, robots.pending_blasts());
    robots.tick(0.4f, std::nullopt);
    CHECK_EQ(0, robots.pending_blasts());

    // Death spec 0: no explosion, no blast.
    Enemy& quiet = robots.add(1, retroeng::Vec3{0.0f, 0.0f, 100.0f}, 0.0f,
                              0x200);
    quiet.take_damage(Damage{500.0f, DamageKind::Direct,
                             retroeng::Vec3::zero(), false});
    CHECK(quiet.dead());
    CHECK_EQ(0, robots.pending_blasts());
}

void robots_explodes_on_death_test() {
    EnemyType type = test_type(0, 7, 50);

    // No record at all: a type with no death parts is one explosion.
    CHECK(Robots::explodes_on_death(&type));
    type.death.push_back({0, 0, 0, 0});
    CHECK(!Robots::explodes_on_death(&type));

    // The spec: 0 nothing, 1 the explosion alone.
    type = test_type(0, 7, 50, 0, 0);
    CHECK(!Robots::explodes_on_death(&type));
    type = test_type(0, 7, 50, 0, 1);
    CHECK(Robots::explodes_on_death(&type));

    // 2 and up: the kind word decides, defaulting to kind 0 for a single part
    // at the origin and kind 1 otherwise.
    type = test_type(0, 7, 50, 0, 2);
    type.death_kind = 0;
    CHECK(!Robots::explodes_on_death(&type));
    type.death_kind = 1;
    CHECK(Robots::explodes_on_death(&type));
    type.death_kind.reset();
    type.death.push_back({0, 0, 0, 0});
    CHECK(!Robots::explodes_on_death(&type));
    type.death[0] = {3, 10, 0, 0};
    CHECK(Robots::explodes_on_death(&type));
    type.death[0] = {3, 10, 0, 0};
    type.death.push_back({0, 0, 0, 0});
    CHECK(Robots::explodes_on_death(&type));

    CHECK(!Robots::explodes_on_death(nullptr));
}

/// A headless data folder (no banks): what a RobotLooks' TextureStore needs.
class LooksData {
public:
    LooksData() : dir_(unique_temp_dir("skynet_robot_looks")) {
        std::ofstream(dir_ / "MDMDMAP2.BSA").put('\0');
        data_ = skynet::formats::GameData::open(dir_.string());
        CHECK(data_ != nullptr);
    }
    ~LooksData() {
        std::error_code ignored;
        std::filesystem::remove_all(dir_, ignored);
    }

    skynet::formats::GameData& data() { return *data_; }

private:
    std::filesystem::path dir_;
    std::unique_ptr<skynet::formats::GameData> data_;
};

/// A frame's shot is drawn on the frame-build thread while the next tick runs:
/// the robot may die (or its map go) first, so posing the shot never reads it.
void robots_shot_outlives_robot_test() {
    LooksData folder;
    skynet::TextureStore textures(nullptr, folder.data());
    RobotLooks looks(textures);
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais({test_type(0, 7, 50)});

    constexpr skynet::Look look = skynet::Look::Original;

    RobotShot shot;
    {
        Robots robots(ais, models, world);
        shot.catch_robot(robots.add(0, retroeng::Vec3{}), look, std::nullopt);
    }

    CHECK_EQ(1, static_cast<int>(shot.recipe().size()));
    CHECK(shot.mod() == nullptr);
    const RobotRig& rig = looks.pose(shot, look, &ais).rig();
    CHECK_EQ(1, static_cast<int>(rig.segments().size()));
    CHECK_EQ(1, looks.pose_count());
}

/// A robot made where a dead one lived (a load, a restart) gets its own pose:
/// the looks know robots by id, not by address.
void robots_new_robot_fresh_pose_test() {
    LooksData folder;
    skynet::TextureStore textures(nullptr, folder.data());
    RobotLooks looks(textures);
    CollisionWorld world;
    EnemyModels models(nullptr);
    const AisData ais = test_ais({test_type(0, 7, 50), test_type(1, 7, 50)});
    constexpr skynet::Look look = skynet::Look::Original;

    RobotShot shot;
    const RobotRig* first = nullptr;
    {
        Robots robots(ais, models, world);
        shot.catch_robot(robots.add(0, retroeng::Vec3{}), look, std::nullopt);
        first = &looks.pose(shot, look, &ais).rig();
        looks.sweep();
    }
    const skynet::enemies::RobotId first_id = shot.id();

    Robots robots(ais, models, world);
    shot.catch_robot(robots.add(1, retroeng::Vec3{}), look, std::nullopt);
    CHECK(shot.id() != first_id);
    const RobotRig& rig = looks.pose(shot, look, &ais).rig();
    CHECK(&rig != first);
    CHECK(&rig == &looks.rig(shot, look, &ais));
}

}  // namespace

TEST_SUITE("robots") {

TEST_CASE("robots: robots add and stand test") {
    robots_add_and_stand_test();
}

TEST_CASE("robots: robots populate test") {
    robots_populate_test();
}

TEST_CASE("robots: robots spawn cap test") {
    robots_spawn_cap_test();
}

TEST_CASE("robots: robots snapshot restore test") {
    robots_snapshot_restore_test();
}

TEST_CASE("robots: robots tick window test") {
    robots_tick_window_test();
}

TEST_CASE("robots: robots death blast test") {
    robots_death_blast_test();
}

TEST_CASE("robots: robots explodes on death test") {
    robots_explodes_on_death_test();
}

TEST_CASE("robots: robots shot outlives robot test") {
    robots_shot_outlives_robot_test();
}

TEST_CASE("robots: robots new robot fresh pose test") {
    robots_new_robot_fresh_pose_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
