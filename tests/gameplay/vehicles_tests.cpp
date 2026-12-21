#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/map_file.h"
#include "assets/missions/mission_table.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/hud/hud_state.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/map_border.h"
#include "gameplay/vehicles/ramming.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_guns.h"
#include "world/missions/vehicle_mode.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"
#include "gameplay/vehicles/vehicle_rig.h"

namespace skynet_tests {

using retroeng::TickInput;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::formats::GameKind;
using skynet::formats::MapFile;
using skynet::Damage;
using skynet::DamageKind;
using skynet::DamageTargets;
using skynet::Damageable;
using skynet::missions::Mission;
using skynet::missions::MissionTable;
using skynet::missions::PlayerMode;
using skynet::campaign::Soldier;
using skynet::player::PlayerActions;
using skynet::player::PlayerController;
using skynet::vehicles::BorderBox;
using skynet::vehicles::Hull;
using skynet::vehicles::MapBorder;
using skynet::vehicles::RamEvent;
using skynet::vehicles::RamOutcome;
using skynet::vehicles::Ramming;
using skynet::vehicles::VehicleController;
using skynet::vehicles::VehicleGuns;
using skynet::missions::VehicleMode;
using skynet::missions::VehicleModes;
using skynet::weapons::FireResult;
using skynet::weapons::Inventory;
using skynet::weapons::Shooter;
using skynet::weapons::WeaponTable;

namespace {

constexpr float dt = 1.0f / 60.0f;

bool near(float expected, float actual, float tolerance = 1e-3f) {
    return std::fabs(expected - actual) <= tolerance;
}

/// Same, in a function call so a braced value's commas stay inside the
/// parentheses of CHECK's argument.
template <typename T>
bool same(const T& a, const T& b) {
    return a == b;
}

PlayerActions vehicle_actions() {
    PlayerActions a;
    a.forward = 0;
    a.back = 1;
    a.left = 2;
    a.right = 3;
    a.run = 4;
    a.jump = 5;
    a.crouch = 6;
    a.turn_left = 7;
    a.turn_right = 8;
    a.look_up = 9;
    a.look_down = 10;
    a.slide = 11;
    return a;
}

std::uint64_t mask(int action) { return TickInput::bit(action); }

TriangleGrid floor_grid(float y) {
    constexpr float half = 100000.0f;
    std::vector<Triangle> triangles;
    triangles.push_back(
        Triangle{{-half, y, -half}, {half, y, -half}, {half, y, half}, -1});
    triangles.push_back(
        Triangle{{-half, y, -half}, {half, y, half}, {-half, y, half}, -1});
    return TriangleGrid(std::move(triangles));
}

/// A damage target the tests can aim at.
struct DummyTarget : Damageable {
    Vec3 center;
    float rad = 10.0f;
    bool alive_ = true;
    float points = 100.0f;
    int hits = 0;

    Vec3 centre() const override { return center; }
    float radius() const override { return rad; }
    bool alive() const override { return alive_; }
    void take_damage(const Damage& damage) override {
        ++hits;
        points -= damage.points;
        if (points <= 0.0f) {
            alive_ = false;
        }
    }
};

Bytes& marker(Bytes& bytes, std::uint32_t next, int x, int y, int z,
              int type) {
    const auto sub = static_cast<std::uint32_t>(
        static_cast<int>(bytes.size()) + MapFile::head_length);
    return bytes.u32(next)
        .u32(0)
        .u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z))
        .u8(3)
        .u32(sub)
        .u16(299 * 128 + type)
        .u16(0)
        .u8(0)
        .u8(0)
        .u32(0)
        .u8(0);
}

/// A 1 x 1 map whose one cell chain holds five placement markers and a
/// marker-3 ceiling.
Bytes marker_map() {
    constexpr int first = MapFile::grid_offset + 4;  // a 1 x 1 grid
    constexpr int stride = 36;
    auto offset = [](int index) {
        return static_cast<std::uint32_t>(first + index * stride);
    };

    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.pad_to(MapFile::defaults_head_offset)
        .u32(0)
        .zeros(4)
        .u32(2);
    bytes.pad_to(MapFile::grid_offset).u32(offset(0));
    marker(bytes, offset(1), 0, 0, 0, 30);
    marker(bytes, offset(2), 100, 0, -200, 30);
    marker(bytes, offset(3), 500, 0, 0, 30);
    marker(bytes, offset(4), 300, 0, 0, 31);
    marker(bytes, offset(5), 400, 0, -100, 31);
    marker(bytes, 0, 0, -500, 0, 3);
    CHECK_EQ(static_cast<std::size_t>(first + 6 * stride), bytes.size());
    return bytes;
}

void mission_table_test() {
    const MissionTable& sky = MissionTable::sky_net();
    CHECK_EQ(static_cast<std::size_t>(8), sky.missions().size());
    CHECK(same(Mission{1, 210, PlayerMode::Foot, "SEQ10", std::nullopt},
               sky.missions()[0]));
    CHECK(same(Mission{7, 270, PlayerMode::Hk, "SEQ70", std::nullopt},
               sky.missions()[6]));
    CHECK_EQ(210, sky.by_number(1)->start_map);
    CHECK(!sky.by_number(9).has_value());
    CHECK_EQ(2, sky.index_of(Mission{3, 0, PlayerMode::Foot}));
    CHECK_EQ(-1, sky.index_of(Mission{9, 0, PlayerMode::Foot}));
    CHECK_EQ(270, sky.starting_on(270)->start_map);
    CHECK(!sky.starting_on(271).has_value());
    CHECK_EQ(1, sky.for_map(214)->number);
    CHECK_EQ(5, sky.for_map(250)->number);
    CHECK_EQ(7, sky.for_map(271)->number);
    CHECK(!sky.for_map(999).has_value());
    CHECK_EQ(2, sky.after(Mission{1, 210, PlayerMode::Foot})->number);
    CHECK(!sky.after(Mission{8, 280, PlayerMode::Foot}).has_value());
    CHECK(!sky.after(Mission{9, 0, PlayerMode::Foot}).has_value());

    const MissionTable& shock = MissionTable::future_shock();
    CHECK_EQ(static_cast<std::size_t>(17), shock.missions().size());
    CHECK(!shock.by_number(4).has_value());
    CHECK_EQ(50, shock.by_number(5)->start_map);
    CHECK_EQ(3, shock.index_of(Mission{5, 0, PlayerMode::Foot}));
    CHECK_EQ(20, shock.starting_on(20)->start_map);
    CHECK(!shock.starting_on(21).has_value());
    CHECK_EQ(2, shock.for_map(21)->number);

    CHECK(&MissionTable::for_game(GameKind::SkyNet) == &sky);
    CHECK(&MissionTable::for_game(GameKind::FutureShock) == &shock);
    CHECK(&MissionTable::for_game(GameKind::None) == &sky);

    const MissionTable custom({{4, 40, PlayerMode::Jeep}});
    CHECK_EQ(4, custom.by_number(4)->number);
    CHECK_EQ(40, custom.for_map(41)->start_map);
}

void soldier_test() {
    CollisionWorld world;
    PlayerController player(world);
    player.spawn(Vec3{10.0f, 20.0f, 30.0f}, 0.0f);
    Soldier soldier(player);

    CHECK(near(1000.0f, soldier.max_health));
    CHECK(near(1000.0f, soldier.health));
    CHECK(near(0.0f, soldier.armour));
    CHECK(soldier.alive());
    CHECK(near(0.0f, soldier.radius()));
    CHECK(same(Vec3{10.0f, 61.5f, 30.0f}, soldier.centre()));

    float wounded = 0.0f;
    int pained = 0;
    soldier.wounded = [&](float points) { wounded += points; };
    soldier.pained = [&] { ++pained; };

    soldier.hurt(100.0f);
    CHECK(near(900.0f, soldier.health));
    CHECK(near(100.0f, wounded));
    CHECK_EQ(1, pained);

    soldier.hurt(50.0f, true);
    CHECK(near(850.0f, soldier.health));
    CHECK(near(150.0f, wounded));
    CHECK_EQ(1, pained);

    soldier.armour = 0.5f;
    soldier.health = 1000.0f;
    soldier.hurt(100.0f);
    CHECK(near(0.5f - Soldier::armour_wear * 100.0f, soldier.armour, 1e-5f));
    CHECK(near(1000.0f - (1.0f - soldier.armour) * 100.0f, soldier.health,
               1e-2f));
    CHECK_EQ(2, pained);

    soldier.add_armour(0.9f);
    CHECK(near(1.0f, soldier.armour));
    soldier.add_armour(-2.0f);
    CHECK(near(0.0f, soldier.armour));

    soldier.health = 100.0f;
    soldier.heal_percent(10);
    CHECK(near(200.0f, soldier.health));
    soldier.heal_percent(1000);
    CHECK(near(1000.0f, soldier.health));

    soldier.god = true;
    soldier.hurt(500.0f);
    CHECK(near(1000.0f, soldier.health));
    soldier.god = false;

    float remote = 0.0f;
    soldier.remote = [&](float points) { remote += points; };
    soldier.hurt(250.0f);
    CHECK(near(250.0f, remote));
    CHECK(near(1000.0f, soldier.health));
    soldier.remote = nullptr;

    soldier.health = 10.0f;
    soldier.take_damage(Damage{50.0f, DamageKind::Blast, Vec3{}, false});
    CHECK(near(0.0f, soldier.health));
    CHECK(!soldier.alive());
    soldier.hurt(100.0f);
    CHECK(near(0.0f, soldier.health));

    soldier.reset();
    CHECK(near(1000.0f, soldier.health));
    CHECK(near(0.0f, soldier.armour));
}

void vehicle_modes_test() {
    CHECK(VehicleMode::Foot ==
          VehicleModes::from(PlayerMode::Foot));
    CHECK(VehicleMode::Jeep ==
          VehicleModes::from(PlayerMode::Jeep));
    CHECK(VehicleMode::Hk == VehicleModes::from(PlayerMode::Hk));

    CHECK(VehicleMode::Foot ==
          VehicleModes::for_mission(GameKind::SkyNet, nullptr, 210));
    CHECK(VehicleMode::Jeep ==
          VehicleModes::for_mission(GameKind::SkyNet, nullptr, 220));
    CHECK(VehicleMode::Jeep ==
          VehicleModes::for_mission(GameKind::SkyNet, nullptr, 263));
    CHECK(VehicleMode::Hk ==
          VehicleModes::for_mission(GameKind::SkyNet, nullptr, 270));
    CHECK(VehicleMode::Hk ==
          VehicleModes::for_mission(GameKind::SkyNet, nullptr, 271));

    const Mission mission1{1, 210, PlayerMode::Foot};
    CHECK(VehicleMode::Foot ==
          VehicleModes::for_mission(GameKind::SkyNet, &mission1, 271));
    CHECK(VehicleMode::Foot ==
          VehicleModes::for_mission(GameKind::SkyNet, &mission1, 214));

    CHECK(VehicleMode::Jeep ==
          VehicleModes::for_mission(GameKind::FutureShock, nullptr, 20));
    CHECK(VehicleMode::Foot ==
          VehicleModes::for_mission(GameKind::FutureShock, nullptr, 21));
    CHECK(VehicleMode::Hk ==
          VehicleModes::for_mission(GameKind::FutureShock, nullptr, 60));
    CHECK(VehicleMode::Foot ==
          VehicleModes::for_mission(GameKind::FutureShock, nullptr, 61));

    CHECK(skynet::hud::HudVehicle::None ==
          skynet::vehicles::VehicleRig::hud_vehicle(VehicleMode::Foot));
    CHECK(skynet::hud::HudVehicle::Jeep ==
          skynet::vehicles::VehicleRig::hud_vehicle(VehicleMode::Jeep));
    CHECK(skynet::hud::HudVehicle::Hk ==
          skynet::vehicles::VehicleRig::hud_vehicle(VehicleMode::Hk));
}

void hull_test() {
    CollisionWorld world;
    PlayerController player(world);
    player.spawn(Vec3{1.0f, 2.0f, 3.0f}, 0.0f);
    VehicleController jeep(world, player);
    jeep.enter(VehicleMode::Jeep);
    Soldier soldier(player);
    Hull hull(jeep, &soldier);

    CHECK(near(1000.0f, hull.points));
    CHECK(near(1000.0f, hull.max_points()));
    CHECK(near(1.0f, hull.fraction()));
    CHECK(near(55.0f, hull.radius()));
    CHECK(same(Vec3{1.0f, 72.0f, 3.0f}, hull.centre()));
    CHECK(hull.alive());

    float hurt = 0.0f;
    int destroyed = 0;
    hull.hurt = [&](float points) { hurt += points; };
    hull.destroyed = [&] { ++destroyed; };

    hull.hit(400.0f);
    CHECK(near(600.0f, hull.points));
    CHECK(near(0.6f, hull.fraction()));
    CHECK(near(400.0f, hurt));
    CHECK_EQ(0, destroyed);

    hull.god = true;
    hull.hit(100.0f);
    CHECK(near(600.0f, hull.points));
    hull.god = false;

    // God mode is the soldier's: the cheat sets only Soldier::god, and the hull
    // takes nothing then (0.42.2).
    soldier.god = true;
    hull.hit(100.0f);
    CHECK(near(600.0f, hull.points));
    soldier.god = false;

    float remote = 0.0f;
    hull.remote = [&](float points) { remote += points; };
    hull.hit(100.0f);
    CHECK(near(100.0f, remote));
    CHECK(near(600.0f, hull.points));
    hull.remote = nullptr;

    hull.reset();
    CHECK(near(1000.0f, hull.points));

    soldier.health = 500.0f;
    hull.hit(2000.0f);
    CHECK(near(0.0f, hull.points));
    CHECK(near(0.0f, soldier.health));
    CHECK_EQ(1, destroyed);
    CHECK(!hull.alive());

    hull.reset();
    CHECK(!hull.alive());  // the soldier is still dead

    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    soldier.reset();
    VehicleController hk(world, player);
    hk.enter(VehicleMode::Hk);
    Hull hk_hull(hk, &soldier);
    CHECK(near(1500.0f, hk_hull.points));
    CHECK(near(1500.0f, hk_hull.max_points()));
    CHECK(near(80.0f, hk_hull.radius()));
    CHECK(same(Vec3{0.0f, 110.0f, 0.0f}, hk_hull.centre()));
}

void ramming_test() {
    CHECK(near(50.0f, Ramming::damage_at(100.0f)));
    CHECK(near(50.0f, Ramming::damage_at(101.0f)));
    CHECK(near(0.0f, Ramming::damage_at(-100.0f)));
    CHECK(near(0.0f, Ramming::damage_at(1.9f)));
    CHECK(near(1.0f, Ramming::damage_at(3.0f)));

    {
        CollisionWorld world;
        DamageTargets targets;
        DummyTarget target;
        target.center = Vec3{0.0f, 50.0f, 0.0f};
        target.rad = 20.0f;
        target.points = 120.0f;
        targets.add(&target);

        Ramming ramming(world, targets);
        std::vector<Damageable*> touching;
        ramming.touching(Vec3{0.0f, 0.0f, 0.0f}, 0.0f, touching);
        CHECK_EQ(static_cast<std::size_t>(1), touching.size());
        ramming.touching(Vec3{300.0f, 0.0f, 0.0f}, 0.0f, touching);
        CHECK(touching.empty());

        std::vector<RamEvent> events;
        ramming.rammed = [&](const RamEvent& event) { events.push_back(event); };

        CHECK(RamOutcome::None ==
              ramming.check(Vec3{0.0f, 0.0f, -500.0f}, 0.0f, Vec3{}, 0.0f,
                            1.0f, dt));
        CHECK(target.hits == 0);

        const Vec3 pre{0.0f, 0.0f, -500.0f};
        CHECK(RamOutcome::Bounced ==
              ramming.check(pre, 0.0f, Vec3{}, 0.0f, 100.0f, dt));
        CHECK_EQ(1, target.hits);
        CHECK(near(70.0f, target.points));
        CHECK_EQ(static_cast<std::size_t>(1), events.size());
        CHECK(near(50.0f, events[0].points));
        CHECK(events[0].outcome == RamOutcome::Bounced);

        CHECK(RamOutcome::Stopped ==
              ramming.check(pre, 0.0f, Vec3{}, 0.0f, 100.0f, dt));
        CHECK_EQ(1, target.hits);
        CHECK_EQ(static_cast<std::size_t>(2), events.size());
        CHECK(events[1].outcome == RamOutcome::Stopped);

        CHECK(RamOutcome::None ==
              ramming.check(pre, 0.0f, Vec3{}, 0.0f, 0.0f, 0.4f));
        CHECK(RamOutcome::Bounced ==
              ramming.check(pre, 0.0f, Vec3{}, 0.0f, 100.0f, dt));
        CHECK_EQ(2, target.hits);

        // Standing inside the target's reach before the move: not a ram.
        CHECK(RamOutcome::None ==
              ramming.check(Vec3{}, 0.0f, Vec3{}, 0.0f, 100.0f, dt));
    }

    {
        CollisionWorld world;
        DamageTargets targets;
        DummyTarget target;
        target.center = Vec3{0.0f, 50.0f, 0.0f};
        target.rad = 20.0f;
        target.points = 40.0f;
        targets.add(&target);

        Ramming ramming(world, targets);
        CHECK(RamOutcome::DroveThrough ==
              ramming.check(Vec3{0.0f, 0.0f, -500.0f}, 0.0f, Vec3{}, 0.0f,
                            100.0f, dt));
        CHECK(!target.alive());
    }

    {
        // A breakable record owned by its triangles (the car-wash door).
        std::vector<Triangle> triangles;
        triangles.push_back(Triangle{{-20.0f, 50.0f, 0.0f},
                                     {20.0f, 50.0f, 0.0f},
                                     {0.0f, 50.0f, 40.0f}, 42});
        TriangleGrid grid(std::move(triangles));
        CollisionWorld world;
        world.add(grid);
        DamageTargets targets;
        DummyTarget door;
        door.center = Vec3{0.0f, 50.0f, 20.0f};
        door.rad = 0.0f;
        door.points = 60.0f;
        targets.register_owner(42, &door);

        Ramming ramming(world, targets);
        std::vector<Damageable*> touching;
        ramming.touching(Vec3{0.0f, 0.0f, 0.0f}, 0.0f, touching);
        CHECK_EQ(static_cast<std::size_t>(1), touching.size());
        CHECK(touching[0] == &door);

        CHECK(RamOutcome::Bounced ==
              ramming.check(Vec3{0.0f, 0.0f, -500.0f}, 0.0f, Vec3{}, 0.0f,
                            100.0f, dt));
        CHECK_EQ(1, door.hits);
        CHECK(near(10.0f, door.points));
        CHECK(door.alive());
    }
}

void vehicle_guns_test() {
    // DOS v1.01 0x1257a4: FIRE {0, 24, 21}, THROW {15, 25, 22} by mode.
    CHECK_EQ(24, VehicleGuns::gun_of(VehicleMode::Jeep));
    CHECK_EQ(25, VehicleGuns::pod_of(VehicleMode::Jeep));
    CHECK_EQ(21, VehicleGuns::gun_of(VehicleMode::Hk));
    CHECK_EQ(22, VehicleGuns::pod_of(VehicleMode::Hk));
    CHECK_EQ(-1, VehicleGuns::gun_of(VehicleMode::Foot));
    CHECK_EQ(-1, VehicleGuns::pod_of(VehicleMode::Foot));
    CHECK(VehicleGuns::records(VehicleMode::Jeep) ==
          std::vector<int>({24, 25}));
    CHECK(VehicleGuns::records(VehicleMode::Hk) ==
          std::vector<int>({21, 22}));
    CHECK(VehicleGuns::records(VehicleMode::Foot).empty());

    const WeaponTable table = WeaponTable::shipped();
    CHECK(VehicleGuns::energy_pool <
          static_cast<int>(table.pools.size()));
    CHECK(VehicleGuns::rocket_pool <
          static_cast<int>(table.pools.size()));
    CHECK(24 < static_cast<int>(table.weapons.size()));
    CHECK(table.weapons[24].pool == VehicleGuns::energy_pool);

    Inventory inventory(table);
    VehicleGuns jeep(VehicleMode::Jeep);

    auto pull = jeep.trigger(false, inventory);
    CHECK(pull.has_value());
    CHECK_EQ(24, pull->record);
    CHECK(!pull->mirror);
    jeep.fired(false, FireResult::Fired);
    pull = jeep.trigger(false, inventory);
    CHECK(pull.has_value());
    CHECK(pull->mirror);
    jeep.fired(false, FireResult::Dry);
    pull = jeep.trigger(false, inventory);
    CHECK(pull.has_value());
    CHECK(pull->mirror);

    pull = jeep.trigger(true, inventory);
    CHECK(pull.has_value());
    CHECK_EQ(25, pull->record);
    CHECK(!pull->mirror);
    jeep.fired(true, FireResult::Fired);
    pull = jeep.trigger(true, inventory);
    CHECK(pull.has_value());
    CHECK(pull->mirror);

    // The energy pool recharges 300 a second, firing or not (DOS 0x13202b).
    const int max = table.pools[VehicleGuns::energy_pool].max;
    auto state = inventory.save();
    state.pools[VehicleGuns::energy_pool] = max - 500;
    inventory.restore(state);
    const int before = inventory.pool(VehicleGuns::energy_pool);
    jeep.fired(false, FireResult::Fired);
    jeep.tick(inventory, 0.4f);
    CHECK_EQ(before + 120, inventory.pool(VehicleGuns::energy_pool));

    // No overheat: an emptied gun still pulls (the system clicks it dry).
    state.pools[VehicleGuns::energy_pool] = 0;
    inventory.restore(state);
    CHECK(jeep.trigger(false, inventory).has_value());

    Shooter shooter;
    shooter.velocity = Vec3{10.0f, 20.0f, 30.0f};
    const Shooter jeep_aim = jeep.aim(shooter);
    CHECK(Vec3{} == jeep_aim.velocity);

    VehicleGuns hk(VehicleMode::Hk);
    CHECK_EQ(21, hk.gun());
    CHECK_EQ(22, hk.pod());
    const Shooter hk_aim = hk.aim(shooter);
    CHECK(same(Vec3{10.0f, 20.0f, 30.0f}, hk_aim.velocity));
}

void map_border_test() {
    CHECK(!MapBorder::none().fenced());
    {
        CollisionWorld world;
        PlayerController body(world);
        body.spawn(Vec3{50.0f, 0.0f, 100.0f}, 0.0f);
        bool hint = false;
        MapBorder empty(std::vector<BorderBox>{});
        CHECK(!empty.clamp(body, Vec3{}, hint));
        CHECK(!hint);
    }

    MapBorder border(std::vector<BorderBox>{
        BorderBox{Vec2{0.0f, 0.0f}, Vec2{400.0f, 400.0f}}});
    CHECK(border.fenced());
    CHECK_EQ(static_cast<std::size_t>(1), border.boxes().size());
    CHECK(border.inside(Vec3{0.0f, 0.0f, 0.0f}));
    CHECK(border.inside(Vec3{50.0f, 0.0f, 399.0f}));
    CHECK(!border.inside(Vec3{400.0f, 0.0f, 0.0f}));
    CHECK(!border.inside(Vec3{50.0f, 0.0f, 400.0f}));
    CHECK(!border.inside(Vec3{-1.0f, 0.0f, 50.0f}));
    CHECK_EQ(0, border.box_at(Vec3{50.0f, 0.0f, 50.0f}));
    CHECK_EQ(-1, border.box_at(Vec3{500.0f, 0.0f, 50.0f}));

    CollisionWorld world;
    PlayerController body(world);
    body.spawn(Vec3{50.0f, 0.0f, 100.0f}, 0.0f);
    bool hint = false;

    // A move out of the fence is undone and the speed zeroed; the restore
    // lands in the edge band, which prints the hint once.
    body.position = Vec3{500.0f, 0.0f, 100.0f};
    body.velocity = Vec3{5.0f, 0.0f, 0.0f};
    CHECK(border.clamp(body, Vec3{50.0f, 0.0f, 100.0f}, hint));
    CHECK(same(Vec3{50.0f, 0.0f, 100.0f}, body.position));
    CHECK(same(Vec3{}, body.velocity));
    CHECK(!hint);
    CHECK(!border.clamp(body, Vec3{50.0f, 0.0f, 100.0f}, hint));
    CHECK(hint);
    CHECK(!border.clamp(body, Vec3{50.0f, 0.0f, 100.0f}, hint));
    CHECK(!hint);

    // The refuge rule: a move that starts outside the fence too stands.
    CHECK(!border.clamp(body, Vec3{900.0f, 0.0f, 100.0f}, hint));

    // Noclip ignores the fence.
    body.noclip = true;
    CHECK(!border.clamp(body, Vec3{50.0f, 0.0f, 100.0f}, hint));
    body.noclip = false;

    // The hint arms once per entry into the edge band.
    body.position = Vec3{200.0f, 0.0f, 200.0f};
    CHECK(!border.clamp(body, Vec3{200.0f, 0.0f, 200.0f}, hint));
    CHECK(!hint);
    body.position = Vec3{10.0f, 0.0f, 100.0f};
    CHECK(!border.clamp(body, Vec3{10.0f, 0.0f, 100.0f}, hint));
    CHECK(hint);
    CHECK(!border.clamp(body, Vec3{10.0f, 0.0f, 100.0f}, hint));
    CHECK(!hint);
    body.position = Vec3{200.0f, 0.0f, 200.0f};
    CHECK(!border.clamp(body, Vec3{200.0f, 0.0f, 200.0f}, hint));
    CHECK(!hint);
    body.position = Vec3{10.0f, 0.0f, 100.0f};
    CHECK(!border.clamp(body, Vec3{10.0f, 0.0f, 100.0f}, hint));
    CHECK(hint);

    // From a MAP: type 30 and 31 pairs, the odd marker ignored.
    const Bytes bytes = marker_map();
    const auto map = MapFile::parse(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    const MapBorder fence = MapBorder::from(*map);
    CHECK_EQ(static_cast<std::size_t>(2), fence.boxes().size());
    CHECK(same(Vec2{0.0f, 0.0f}, fence.boxes()[0].min));
    CHECK(same(Vec2{100.0f, 200.0f}, fence.boxes()[0].max));
    CHECK(same(Vec2{300.0f, 0.0f}, fence.boxes()[1].min));
    CHECK(same(Vec2{400.0f, 100.0f}, fence.boxes()[1].max));
    CHECK(fence.inside(Vec3{50.0f, 0.0f, 50.0f}));
    CHECK(!fence.inside(Vec3{500.0f, 0.0f, 50.0f}));

    CHECK(near(484.0f, VehicleController::ceiling_of(*map)));
}

void vehicle_controller_test() {
    CHECK_EQ(69, VehicleController::engine_sound(VehicleMode::Jeep));
    CHECK_EQ(48, VehicleController::engine_sound(VehicleMode::Hk));
    CHECK_EQ(-1, VehicleController::engine_sound(VehicleMode::Foot));
    CHECK(std::string(VehicleController::cockpit_model(VehicleMode::Jeep)) ==
          "HUMMER.3D");
    CHECK(std::string(VehicleController::cockpit_model(VehicleMode::Hk)) ==
          "HKCOCKPT.3D");
    CHECK(std::string(VehicleController::cockpit_model(VehicleMode::Foot))
              .empty());
    CHECK(same(Vec3{26.0f, -22.0f, -8.0f},
               VehicleController::cockpit_offset(VehicleMode::Jeep)));
    CHECK(same(Vec3{0.0f, -4.0f, -16.0f},
               VehicleController::cockpit_offset(VehicleMode::Hk)));
    CHECK(same(Vec3{}, VehicleController::cockpit_offset(VehicleMode::Foot)));

    // Entering: the seat, the eye and the HK's entry rise.
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Hk, true);
        CHECK(player.mover == &vehicle);
        CHECK(near(110.0f, player.eye));
        CHECK(near(365.0f, player.position.y));
        CHECK(near(80.0f, vehicle.sphere().radius()));

        vehicle.enter(VehicleMode::Jeep);
        CHECK(near(70.0f, player.eye));
        CHECK(near(55.0f, vehicle.sphere().radius()));

        vehicle.enter(VehicleMode::Foot);
        CHECK(player.mover == nullptr);
        CHECK(near(75.0f, player.eye));
    }

    // The view and the cockpit's placement at rest.
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Jeep);
        const auto view = vehicle.view(0.0f);
        CHECK(near(70.0f, view.eye.y));
        CHECK(near(0.0f, view.forward.x));
        CHECK(near(0.0f, view.forward.y));
        CHECK(near(-1.0f, view.forward.z));
        CHECK(near(1.0f, view.up.y));

        const auto cockpit = vehicle.cockpit_world(0.0f);
        const Vec3 at =
            cockpit.transform_point(Vec3{0.0f, 0.0f, 0.0f});
        CHECK(near(26.0f, at.x));
        CHECK(near(48.0f, at.y));
        CHECK(near(-8.0f, at.z));
    }

    // #85: far from the world's origin the drawn view is the exact direction.
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{60000.0f, 500.0f, -60000.0f}, 0.3f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Jeep);
        const auto view = vehicle.view(0.0f);
        CHECK(near(view.forward.x, -view.view.m[2], 1e-6f));
        CHECK(near(view.forward.z, -view.view.m[10], 1e-6f));
    }

    // The jeep drives off on the ground.
    {
        CollisionWorld world;
        TriangleGrid grid = floor_grid(0.0f);
        world.add(grid);
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Jeep);
        const PlayerActions actions = vehicle_actions();
        TickInput tick;
        tick.down = mask(actions.forward);
        for (int i = 0; i < 120; ++i) {
            vehicle.step(player, tick, dt, actions);
        }
        CHECK(vehicle.on_floor());
        CHECK(vehicle.speed > 100.0f);
        CHECK(player.position.z < -50.0f);
        CHECK(near(0.0f, vehicle.wheel()));
        CHECK(near(VehicleController::jeep_eye, player.eye));
        CHECK(player.mover == &vehicle);
    }

    // The HK flies along its view and never above the ceiling.
    {
        CollisionWorld world;
        TriangleGrid grid = floor_grid(0.0f);
        world.add(grid);
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 100.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Hk);
        const PlayerActions actions = vehicle_actions();
        TickInput forward;
        forward.down = mask(actions.forward);
        for (int i = 0; i < 60; ++i) {
            vehicle.step(player, forward, dt, actions);
        }
        CHECK(!vehicle.on_floor());
        CHECK(player.position.z < -100.0f);
        CHECK(player.velocity.z < 0.0f);

        const float cap = player.position.y + 5.0f;
        vehicle.ceiling = player.eye + cap;
        TickInput climb;
        climb.down = mask(actions.jump);
        for (int i = 0; i < 60; ++i) {
            vehicle.step(player, climb, dt, actions);
        }
        CHECK(player.position.y <= cap + 1e-3f);
        CHECK(player.eye_position().y <= vehicle.ceiling + 1e-3f);
    }

    // The turret turns the camera on the jeep.
    {
        CollisionWorld world;
        TriangleGrid grid = floor_grid(0.0f);
        world.add(grid);
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Jeep);
        const PlayerActions actions = vehicle_actions();
        TickInput look;
        look.look_x = 100.0f;
        vehicle.step(player, look, dt, actions);
        CHECK(vehicle.aim_yaw < 0.0f);
        CHECK(near(vehicle.car_yaw + vehicle.aim_yaw, player.yaw, 1e-5f));
    }
}

void hk_sphere_test() {
    // 0x38e71: the HK's world body is one sphere of 80 at the eye.
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Hk);
        CHECK(near(80.0f, vehicle.sphere().radius()));
        CHECK_EQ(static_cast<std::size_t>(1), vehicle.sphere().offsets().size());
        CHECK(near(VehicleController::hk_eye, vehicle.sphere().offsets()[0].y));
    }

}

void hk_turn_test() {
    constexpr float quarter_turn = 1.5707963f;
    // 0x131600: the mouse and keys set a target turn rate; the rate slews
    // at 0x60000 a second to at most 0x20000 (90 degrees a second).
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 500.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Hk);
        const PlayerActions actions = vehicle_actions();
        TickInput swipe;
        swipe.look_x = -2000.0f;
        float last = player.yaw;
        for (int i = 0; i < 30; ++i) {
            vehicle.step(player, swipe, dt, actions);
            CHECK(player.yaw - last <= quarter_turn * dt + 1e-5f);
            last = player.yaw;
        }
        // The mouse stopped: the turn runs down, it does not stop dead.
        vehicle.step(player, TickInput{}, dt, actions);
        CHECK(player.yaw > last);
    }

    // Held TURN LEFT: the rate builds up to 90 degrees a second.
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 500.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Hk);
        const PlayerActions actions = vehicle_actions();
        TickInput left;
        left.down = mask(actions.turn_left);
        vehicle.step(player, left, dt, actions);
        CHECK(player.yaw < quarter_turn * dt);
        for (int i = 0; i < 90; ++i) {
            vehicle.step(player, left, dt, actions);
        }
        const float before = player.yaw;
        vehicle.step(player, left, dt, actions);
        CHECK(near(quarter_turn * dt, player.yaw - before, 1e-4f));
    }
}

/// How far a second of a steady mouse turns the HK when its motion comes once
/// every `every` ticks, as a slow picture delivers it.
float hk_mouse_turn(int every) {
    constexpr float pixels_per_tick = -8.0f;
    CollisionWorld world;
    PlayerController player(world);
    player.spawn(Vec3{0.0f, 500.0f, 0.0f}, 0.0f);
    VehicleController vehicle(world, player);
    vehicle.enter(VehicleMode::Hk);
    const PlayerActions actions = vehicle_actions();
    for (int i = 0; i < 60; ++i) {
        TickInput tick;
        if (i % every == 0) {
            tick.look_x = pixels_per_tick * static_cast<float>(every);
        }
        vehicle.step(player, tick, dt, actions);
    }
    return player.yaw;
}

void hk_mouse_rate_test() {
    // #110: at 30 pictures a second every other tick has no motion, and the
    // turn was slewed back to nothing before it built up.
    const float smooth = hk_mouse_turn(1);
    CHECK(smooth > 0.3f);
    for (const int every : {2, 3, 4}) {
        CAPTURE(every);
        CHECK(near(smooth, hk_mouse_turn(every), smooth * 0.15f));
    }
}

void hk_bank_test() {
    // Held TURN LEFT: the view banks into the turn by up to 0x80 of 2048
    // (22.5 degrees), slewing at 0xc000 a second (0x131600, 0x1049b0).
    {
        CollisionWorld world;
        PlayerController player(world);
        player.spawn(Vec3{0.0f, 500.0f, 0.0f}, 0.0f);
        VehicleController vehicle(world, player);
        vehicle.enter(VehicleMode::Hk);
        const PlayerActions actions = vehicle_actions();
        TickInput left;
        left.down = mask(actions.turn_left);
        CHECK(near(0.0f, vehicle.roll()));
        for (int i = 0; i < 92; ++i) {
            vehicle.step(player, left, dt, actions);
        }
        CHECK(near(3.14159265f / 8.0f, std::fabs(vehicle.roll()), 0.01f));
    }
}

}  // namespace

TEST_SUITE("vehicles") {

TEST_CASE("vehicles: mission table test") {
    mission_table_test();
}

TEST_CASE("vehicles: soldier test") {
    soldier_test();
}

TEST_CASE("vehicles: vehicle modes test") {
    vehicle_modes_test();
}

TEST_CASE("vehicles: hull test") {
    hull_test();
}

TEST_CASE("vehicles: ramming test") {
    ramming_test();
}

TEST_CASE("vehicles: vehicle guns test") {
    vehicle_guns_test();
}

TEST_CASE("vehicles: map border test") {
    map_border_test();
}

TEST_CASE("vehicles: vehicle controller test") {
    vehicle_controller_test();
}

TEST_CASE("vehicles: hk sphere test") {
    hk_sphere_test();
}

TEST_CASE("vehicles: hk turn test") {
    hk_turn_test();
}

TEST_CASE("vehicles: the hk's mouse turns alike at any frame rate") {
    hk_mouse_rate_test();
}

TEST_CASE("vehicles: hk bank test") {
    hk_bank_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
