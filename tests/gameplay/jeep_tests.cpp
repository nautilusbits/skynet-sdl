// Port of the C# 1.2.0+ jeep, vehicle-gun and map-border tests
// (tests/SkyNet.Game.Tests/Vehicles/VehicleTests.cs, RamAndBorderTests.cs):
// DOS gravity and pedals, the view's dip and lean, the engine's revs, the
// ramp and the edge, the late-latched mouse, the energy without overheat and
// the map extent's hint.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "world/collision/level_collision.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/map_border.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_guns.h"
#include "world/missions/vehicle_mode.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

using retroeng::TickInput;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::LevelCollision;
using skynet::player::PlayerActions;
using skynet::player::PlayerController;
using skynet::vehicles::BorderBox;
using skynet::vehicles::MapBorder;
using skynet::vehicles::VehicleController;
using skynet::vehicles::VehicleGuns;
using skynet::missions::VehicleMode;
using skynet::weapons::FireResult;
using skynet::weapons::Shooter;
using skynet::weapons::WeaponInput;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr float pi = 3.14159265f;
constexpr float dos_angle = pi / 1024.0f;

bool near(float expected, float actual, float tolerance) {
    return std::fabs(expected - actual) <= tolerance;
}

PlayerActions keys() {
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

TickInput look(float x, float y, std::initializer_list<int> actions = {}) {
    TickInput tick;
    for (int a : actions) {
        tick.down |= TickInput::bit(a);
    }
    tick.look_x = x;
    tick.look_y = y;
    return tick;
}

TickInput hold(std::initializer_list<int> actions = {}) {
    return look(0.0f, 0.0f, actions);
}

std::vector<Triangle> flat(float y = 0.0f, float half = 200000.0f) {
    return {Triangle{{-half, y, -half}, {half, y, -half}, {half, y, half}, -1},
            Triangle{{-half, y, -half}, {half, y, half}, {-half, y, half}, -1}};
}

/// A plane through the origin, y = sx*x + sz*z (the car at yaw 0 looks
/// along -Z, right is +X).
std::vector<Triangle> slope(float sx, float sz, float half = 20000.0f) {
    const auto p = [sx, sz](float x, float z) {
        return Vec3{x, sx * x + sz * z, z};
    };
    return {Triangle{p(-half, -half), p(half, -half), p(half, half), -1},
            Triangle{p(-half, -half), p(half, half), p(-half, half), -1}};
}

void run(PlayerController& body, int ticks, const TickInput& input) {
    const PlayerActions actions = keys();
    for (int i = 0; i < ticks; ++i) {
        body.step(input, dt, actions);
    }
}

/// A body in `mode` on `triangles` (a flat floor by default), settled for
/// half a second.
struct Ride {
    TriangleGrid grid;
    CollisionWorld world;
    PlayerController body;
    VehicleController car;

    Ride(VehicleMode mode, std::vector<Triangle> triangles, float y = 1.0f)
        : grid(std::move(triangles)), body(world), car(world, body) {
        world.add(grid);
        body.spawn(Vec3{0.0f, y, 0.0f}, 0.0f);
        car.enter(mode);
        run(body, 30, hold());
    }

    explicit Ride(VehicleMode mode, float y = 1.0f)
        : Ride(mode, flat(), y) {}
};

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (skipped otherwise).
std::string real_data_folder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
    return dir;
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
#endif
}

/// Future Shock's MAP.020 world, when its data is installed next to
/// SkyNET's.
std::optional<skynet::LevelCollisionLoad> shock_map_20() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return std::nullopt;
    }
    const std::optional<std::string> fs =
        skynet::formats::GameDataLocator::other_game_dir(dir);
    if (!fs) {
        return std::nullopt;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(*fs, dir);
    if (!data) {
        return std::nullopt;
    }
    return LevelCollision::load(*data, 20);
}

// ---- jeep ------------------------------------------------------------------

/// DOS v1.01 0x135744: FORWARD adds 1148 / gear whatever the sign of the
/// speed (the gear is 1 when backing, 0x135c67): a car rolling back down a
/// slope can still drive up it (#46).
void forward_throttles_rolling_back() {
    Ride r(VehicleMode::Jeep);
    r.car.speed = -100.0f;
    run(r.body, 1, hold({keys().forward}));
    CHECK(near(-100.0f + VehicleController::jeep_accel * dt, r.car.speed,
               0.01f));
}

/// DOS v1.01 0x135fb4: 0x188 = 392 u/s^2 on every wheel's fall (#46).
void falls_at_dos_gravity() {
    Ride r(VehicleMode::Jeep, flat(-100000.0f), 1000.0f);
    const float before = r.body.velocity.y;
    run(r.body, 1, hold());
    CHECK(near(-392.0f * dt, r.body.velocity.y - before, 0.01f));
}

/// DOS v1.01 0x1361c2: nothing shakes the view with speed; on flat ground
/// it holds still (#46: "the view wobbles").
void view_holds_still_on_flat() {
    Ride r(VehicleMode::Jeep);
    run(r.body, 600, hold({keys().forward}));
    for (int i = 0; i < 30; ++i) {
        run(r.body, 1, hold({keys().forward}));
        CHECK(near(VehicleController::jeep_eye, r.body.eye, 1e-3f));
        CHECK(near(0.0f, r.body.pitch, 1e-4f));
        CHECK(near(0.0f, r.car.roll(), 1e-4f));
    }
}

/// Future Shock MAP.020 west of the moat: going down at speed (wheels
/// hopping) the nose follows the slope (DOS 0x136045).
void nose_follows_downhill() {
    std::optional<skynet::LevelCollisionLoad> level = shock_map_20();
    if (!level || !level->collision.world) {
        return;
    }

    CollisionWorld& world = *level->collision.world;
    PlayerController body(world);
    body.spawn(Vec3{31100.0f, 610.0f, -44950.0f}, -pi / 2.0f);  // facing east
    VehicleController car(world, body);
    car.enter(VehicleMode::Jeep);
    run(body, 30, hold());
    car.speed = VehicleController::jeep_max_speed;
    for (int i = 0; i < 600 && body.position.x < 32200.0f; ++i) {
        run(body, 1, hold({keys().forward}));
    }

    const float want = -std::atan(240.0f / 1500.0f);
    CHECK(near(want, car.tilt_pitch(), 0.05f));
}

/// DOS v1.01 0x135f71: a wheel on the ground has no vertical speed, so a
/// car climbing a ramp or leaving its top never moves up on its own.
void no_launch_from_ramp() {
    const auto p = [](float x, float z) { return Vec3{x, -0.3f * z, z}; };
    std::vector<Triangle> ramp = flat(-2000.0f);
    ramp.push_back(Triangle{p(-500.0f, 100.0f), p(500.0f, 100.0f),
                            p(500.0f, -400.0f), -1});
    ramp.push_back(Triangle{p(-500.0f, 100.0f), p(500.0f, -400.0f),
                            p(-500.0f, -400.0f), -1});
    Ride r(VehicleMode::Jeep, std::move(ramp), 5.0f);
    r.car.speed = 600.0f;
    float up = 0.0f;
    for (int i = 0; i < 300 && r.body.position.z > -700.0f; ++i) {
        run(r.body, 1, hold({keys().forward}));
        up = std::max(up, r.body.velocity.y);
    }

    CHECK(r.body.position.z < -700.0f);
    CHECK_EQ(0.0f, up);
}

/// Future Shock mission 2, MAP.020 (#46): the car leaves the moat's edge
/// and flies onto the far shelf instead of gluing down the wall.
void jumps_the_mission_2_moat() {
    std::optional<skynet::LevelCollisionLoad> level = shock_map_20();
    if (!level || !level->collision.world) {
        return;
    }

    CollisionWorld& world = *level->collision.world;
    PlayerController body(world);
    body.spawn(Vec3{35800.0f, 650.0f, -44950.0f}, pi / 2.0f);  // facing west
    VehicleController car(world, body);
    car.enter(VehicleMode::Jeep);
    run(body, 30, hold());
    car.speed = VehicleController::jeep_max_speed;
    for (int i = 0; i < 1200 && body.position.x > 33800.0f; ++i) {
        run(body, 1, hold({keys().forward}));
    }

    float bottom = 1e30f;
    for (int i = 0; i < 180 && !(car.on_floor() && body.position.x < 33700.0f);
         ++i) {
        run(body, 1, hold({keys().forward}));
        bottom = std::min(bottom, body.position.y);
    }

    CHECK(body.position.x < 33050.0f);
    CHECK(bottom > 300.0f);
}

/// DOS v1.01 0x135dec moves the car by its speed in x/z alone; the wheels
/// then land on the ground there (0x135f71, up to 60 above). Up a slope the
/// car keeps its ground speed; a slide along the plane lost cos^2 of it.
void keeps_ground_speed_uphill() {
    Ride r(VehicleMode::Jeep, slope(0.0f, -1.0f));  // 45 degrees rising ahead
    r.car.speed = 300.0f;
    const float z = r.body.position.z;
    run(r.body, 1, hold({keys().forward}));

    CHECK(near(r.car.speed * dt, z - r.body.position.z, 0.5f));
}

/// #46 (save 8): flat out from the town the jeep reaches the moat's edge
/// at ~420 and lands on its 54 degree far wall; DOS climbs it at full
/// ground speed onto the shelf (x < 33000, y 360). The port crept at 40.
void climbs_out_of_the_mission_2_moat() {
    std::optional<skynet::LevelCollisionLoad> level = shock_map_20();
    if (!level || !level->collision.world) {
        return;
    }

    CollisionWorld& world = *level->collision.world;
    PlayerController body(world);
    body.spawn(Vec3{37100.0f, 520.0f, -44790.0f}, pi / 2.0f);  // facing west
    VehicleController car(world, body);
    car.enter(VehicleMode::Jeep);
    run(body, 30, hold());
    car.speed = VehicleController::jeep_max_speed;
    for (int i = 0; i < 600 && body.position.x > 32900.0f; ++i) {
        run(body, 1, hold({keys().forward}));
    }

    CHECK(body.position.x <= 32900.0f);
}

/// DOS v1.01 0x136193: the slope's pull is clamped to the pedals' range.
void rolls_back_no_faster_than_reverse() {
    Ride r(VehicleMode::Jeep, slope(0.0f, -0.7f));  // ground rises ahead
    float fastest = 0.0f;
    for (int i = 0; i < 600; ++i) {
        run(r.body, 1, hold());
        fastest = std::min(fastest, r.car.speed);
    }

    CHECK(near(-VehicleController::jeep_reverse_speed, fastest, 0.01f));
}

void leans_toward_lower_side() {
    Ride r(VehicleMode::Jeep, slope(-0.3f, 0.0f));  // right side lower
    const auto view = r.car.view(1.0f);
    CHECK(r.car.on_floor());
    CHECK(view.up.x > 0.1f);
    const Vec3 up = r.car.cockpit_world(1.0f).transform_direction(
        Vec3::unit_y());
    CHECK(up.x > 0.1f);
}

void nose_rises_uphill() {
    Ride r(VehicleMode::Jeep, slope(0.0f, -0.3f));  // ground rises ahead
    const auto view = r.car.view(1.0f);
    CHECK(r.car.on_floor());
    CHECK(view.forward.y > 0.1f);
}

/// DOS v1.01 0x135744 / 0x135866 / 0x135969: the throttle lifts the nose,
/// the brake dips it, off the pedals it settles; at most 32/2048 (#46).
void pitches_with_the_pedals() {
    const float most = VehicleController::jeep_dip_max * dos_angle;
    Ride r(VehicleMode::Jeep);
    run(r.body, 5, hold({keys().forward}));
    CHECK(near(most, r.body.pitch, 1e-4f));  // low gears: nose up
    run(r.body, 600, hold({keys().forward}));
    CHECK(near(0.0f, r.body.pitch, 1e-4f));  // top gears: settled
    run(r.body, 20, hold({keys().back}));
    CHECK(near(-most, r.body.pitch, 1e-4f));  // braking: nose down
    run(r.body, 20, hold());
    CHECK(near(0.0f, r.body.pitch, 1e-4f));
}

/// DOS v1.01 0x126abb from 0x135d94: (70 + |v*256|*100 >> 16) of 128, the
/// speed * 5/4 with no wheel down (#46: static engine).
void engine_revs_with_speed() {
    Ride r(VehicleMode::Jeep);
    CHECK(near(70.0f / 128.0f, r.car.engine_pitch(), 1e-4f));
    run(r.body, 600, hold({keys().forward}));
    CHECK(near((70.0f + VehicleController::jeep_max_speed * 100.0f / 256.0f) /
                   128.0f,
               r.car.engine_pitch(), 1e-4f));

    Ride high(VehicleMode::Jeep, 5000.0f);
    high.car.speed = 400.0f;
    run(high.body, 1, hold());
    CHECK(!high.car.on_floor());
    CHECK(near((70.0f + 500.0f * 100.0f / 256.0f) / 128.0f,
               high.car.engine_pitch(), 1e-4f));
}

/// DOS v1.01 0x135a7e: the wheel leans the view (#46: no roll turning).
void leans_into_a_turn() {
    Ride r(VehicleMode::Jeep);
    r.car.speed = 400.0f;
    run(r.body, 30, hold({keys().right}));
    const float want = -r.car.wheel() * r.car.speed * 0x4600 * 256.0f /
                       (1 << 26) * dos_angle;
    CHECK_EQ(1.0f, r.car.wheel());
    CHECK(want < -0.05f);
    CHECK(near(want, r.car.roll(), 1e-4f));
}

/// #51: the turret's and the HK's view (and cockpit) take the mouse before
/// the tick, and the next tick turns them by that motion: no jump back.
void view_shows_mouse_before_tick() {
    const std::pair<VehicleMode, float> cases[] = {{VehicleMode::Jeep, 1.0f},
                                                   {VehicleMode::Hk, 300.0f}};
    for (const auto& [mode, y] : cases) {
        Ride r(mode, y);
        run(r.body, 1, look(100.0f, 40.0f));
        const Vec2 pending{50.0f, 20.0f};
        const Vec3 shown = r.car.view(0.25f, pending).forward;
        const Vec3 cockpit = r.car.cockpit_world(0.25f, pending)
                                 .transform_direction(Vec3{0.0f, 0.0f, -1.0f});
        CHECK(retroeng::distance(shown, r.car.view(1.0f).forward) > 0.01f);

        run(r.body, 1, look(50.0f, 20.0f));
        CHECK(retroeng::distance(shown, r.car.view(0.0f).forward) < 1e-4f);
        const Vec3 after = r.car.cockpit_world(0.0f).transform_direction(
            Vec3{0.0f, 0.0f, -1.0f});
        CHECK(retroeng::distance(cockpit, after) < 1e-4f);
    }
}

// ---- guns ------------------------------------------------------------------

/// A weapon system with `guns` mounted and its records granted.
struct Armed {
    CollisionWorld world;
    WeaponSystem weapons;
    VehicleGuns guns;
    Shooter shooter;

    explicit Armed(VehicleMode mode)
        : weapons(WeaponTable::shipped(), world), guns(mode) {
        for (int record : VehicleGuns::records(mode)) {
            weapons.inventory().grant(record);
        }
        weapons.mount = &guns;
        shooter.eye = Vec3{0.0f, 100.0f, 0.0f};
    }

    int energy() const {
        return weapons.inventory().pool(VehicleGuns::energy_pool);
    }
};

/// DOS 0x13202b adds 300 a second every frame, firing or not.
void energy_recharges_while_firing() {
    Armed a(VehicleMode::Jeep);
    const int start = a.energy();
    for (int i = 0; i < 60; ++i) {
        a.guns.fired(false, FireResult::Fired);
        a.guns.tick(a.weapons.inventory(), dt);
    }

    const int gained = a.energy() - start;
    CHECK((gained >= 295 && gained <= 300));
}

/// DOS has no overheat: the next bolt leaves once the pool holds its 100.
void emptied_gun_fires_at_one_bolt() {
    constexpr int bolt = 100;
    Armed a(VehicleMode::Jeep);
    WeaponInput fire;
    fire.fire = true;
    for (int i = 0; i < 600 && a.energy() >= bolt; ++i) {
        a.weapons.tick(fire, a.shooter, dt);
    }
    CHECK(a.energy() < bolt);

    int ticks = 0;
    int before = a.energy();
    while (ticks < 120 && a.energy() >= before) {
        before = a.energy();
        a.weapons.tick(fire, a.shooter, dt);
        ++ticks;
    }
    CHECK(ticks / 60.0f <= 0.45f);
}

// ---- the map border --------------------------------------------------------

/// A map with no fence still has its extent (FUN_001369d5): FUN_00122789
/// prints the edge hint within 64 units of it, once.
void unfenced_map_hints_at_extent() {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }
    const std::optional<skynet::formats::MapFile> map = data->load_map(215);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    MapBorder border = MapBorder::from(*map);
    CHECK(!border.fenced());
    CollisionWorld world;
    PlayerController body(world);
    const float mid_z = -map->grid_height() * 1024.0f / 2.0f;
    body.spawn(Vec3{map->grid_width() * 512.0f, 0.0f, mid_z}, 0.0f);
    bool hint = true;
    CHECK(!border.clamp(body, body.position, hint));
    CHECK(!hint);

    body.position = Vec3{MapBorder::extent_inset + 40.0f, 0.0f, mid_z};
    CHECK(!border.clamp(body, body.position, hint));
    CHECK(hint);
    CHECK(!border.clamp(body, body.position, hint));
    CHECK(!hint);
}

/// FUN_00122789 prints the edge hint only inside one box: where two
/// overlap, an inner edge is no fence (Future Shock MAP.070, MAP.010).
void edge_inside_another_box_no_hint() {
    MapBorder border(std::vector<BorderBox>{
        BorderBox{Vec2{0.0f, 0.0f}, Vec2{1000.0f, 1000.0f}},
        BorderBox{Vec2{900.0f, 0.0f}, Vec2{2000.0f, 1000.0f}}});
    CollisionWorld world;
    PlayerController body(world);
    body.spawn(Vec3{500.0f, 0.0f, 500.0f}, 0.0f);
    bool hint = true;
    body.position = Vec3{990.0f, 0.0f, 500.0f};
    CHECK(!border.clamp(body, Vec3{980.0f, 0.0f, 500.0f}, hint));
    CHECK(!hint);

    body.position = Vec3{1990.0f, 0.0f, 500.0f};
    CHECK(!border.clamp(body, Vec3{1980.0f, 0.0f, 500.0f}, hint));
    CHECK(hint);
}

}  // namespace

TEST_SUITE("jeep") {

TEST_CASE("jeep: forward throttles rolling back") {
    forward_throttles_rolling_back();
}

TEST_CASE("jeep: falls at dos gravity") {
    falls_at_dos_gravity();
}

TEST_CASE("jeep: view holds still on flat") {
    view_holds_still_on_flat();
}

TEST_CASE("jeep: nose follows downhill") {
    nose_follows_downhill();
}

TEST_CASE("jeep: no launch from ramp") {
    no_launch_from_ramp();
}

TEST_CASE("jeep: jumps the mission 2 moat") {
    jumps_the_mission_2_moat();
}

TEST_CASE("jeep: keeps ground speed uphill") {
    keeps_ground_speed_uphill();
}

TEST_CASE("jeep: climbs out of the mission 2 moat") {
    climbs_out_of_the_mission_2_moat();
}

TEST_CASE("jeep: rolls back no faster than reverse") {
    rolls_back_no_faster_than_reverse();
}

TEST_CASE("jeep: leans toward lower side") {
    leans_toward_lower_side();
}

TEST_CASE("jeep: nose rises uphill") {
    nose_rises_uphill();
}

TEST_CASE("jeep: pitches with the pedals") {
    pitches_with_the_pedals();
}

TEST_CASE("jeep: engine revs with speed") {
    engine_revs_with_speed();
}

TEST_CASE("jeep: leans into a turn") {
    leans_into_a_turn();
}

TEST_CASE("jeep: view shows mouse before tick") {
    view_shows_mouse_before_tick();
}

TEST_CASE("jeep: energy recharges while firing") {
    energy_recharges_while_firing();
}

TEST_CASE("jeep: emptied gun fires at one bolt") {
    emptied_gun_fires_at_one_bolt();
}

TEST_CASE("jeep: unfenced map hints at extent") {
    unfenced_map_hints_at_extent();
}

TEST_CASE("jeep: edge inside another box no hint") {
    edge_inside_another_box_no_hint();
}

}  // TEST_SUITE

}  // namespace skynet_tests
