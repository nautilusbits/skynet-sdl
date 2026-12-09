#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "gameplay/player/player_controller.h"

namespace skynet_tests {

using retroeng::TickInput;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::player::PlayerMover;
using skynet::player::PlayerActions;
using skynet::player::PlayerController;

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr float pi = 3.14159265f;

bool near(float expected, float actual, float tolerance = 1e-3f) {
    return std::fabs(expected - actual) <= tolerance;
}

TriangleGrid floor_grid(float y) {
    constexpr float half = 100000.0f;
    std::vector<Triangle> triangles;
    triangles.push_back(
        Triangle{{-half, y, -half}, {half, y, -half}, {half, y, half}, -1});
    triangles.push_back(
        Triangle{{-half, y, -half}, {half, y, half}, {-half, y, half}, -1});
    return TriangleGrid(std::move(triangles));
}

/// The ground at 0 with a ledge `height` tall whose face is at `edge_z`
/// (walking towards -Z meets it).
TriangleGrid step_grid(float height, float edge_z) {
    constexpr float half = 100000.0f;
    std::vector<Triangle> triangles;
    // The ground.
    triangles.push_back(
        Triangle{{-half, 0.0f, -half}, {half, 0.0f, -half}, {half, 0.0f, half}, -1});
    triangles.push_back(
        Triangle{{-half, 0.0f, -half}, {half, 0.0f, half}, {-half, 0.0f, half}, -1});
    // The face the walk meets.
    triangles.push_back(Triangle{{-half, 0.0f, edge_z}, {half, 0.0f, edge_z},
                                 {half, height, edge_z}, -1});
    triangles.push_back(Triangle{{-half, 0.0f, edge_z}, {half, height, edge_z},
                                 {-half, height, edge_z}, -1});
    // The top.
    triangles.push_back(Triangle{{-half, height, -half}, {half, height, -half},
                                 {half, height, edge_z}, -1});
    triangles.push_back(Triangle{{-half, height, -half}, {half, height, edge_z},
                                 {-half, height, edge_z}, -1});
    return TriangleGrid(std::move(triangles));
}

PlayerActions player_actions() {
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

void player_direction_and_view_test() {
    Vec3 d = PlayerController::direction(0.0f, 0.0f);
    CHECK(near(0.0f, d.x));
    CHECK(near(0.0f, d.y));
    CHECK(near(-1.0f, d.z));
    d = PlayerController::direction(pi / 2.0f, 0.0f);
    CHECK(near(-1.0f, d.x));
    CHECK(near(0.0f, d.z));
    d = PlayerController::direction(0.0f, pi / 4.0f);
    CHECK(near(std::sin(pi / 4.0f), d.y));
    CHECK(near(-std::cos(pi / 4.0f), d.z));

    CollisionWorld world;
    PlayerController player(world);
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    // Move without stepping: the view glides from the spawn snapshot.
    player.position = Vec3{100.0f, 0.0f, 0.0f};
    player.eye = 35.0f;
    const auto view = player.view(0.5f);
    CHECK(near(50.0f, view.eye.x));
    CHECK(near(55.0f, view.eye.y));
    CHECK(near(0.0f, view.yaw));

    const Vec3 at_eye = view.view.transform_point(view.eye);
    CHECK(near(0.0f, at_eye.x));
    CHECK(near(0.0f, at_eye.y));
    CHECK(near(0.0f, at_eye.z));
    const Vec3 ahead = view.view.transform_point(
        view.eye + PlayerController::direction(view.yaw, view.pitch));
    CHECK(near(0.0f, ahead.x));
    CHECK(near(0.0f, ahead.y));
    CHECK(near(-1.0f, ahead.z));
}

void player_walk_test() {
    CollisionWorld world;
    TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);

    const PlayerActions a = player_actions();
    PlayerController player(world);
    TickInput tick;
    // The depenetration skin holds the body a little off the floor, so the
    // first ticks settle it (as a spawn in the C# game does).
    const auto settle = [&player, &tick, &a] {
        tick = TickInput{};
        for (int i = 0; i < 3; ++i) {
            player.step(tick, dt, a);
        }
        CHECK(player.on_floor());
    };

    // Forward: the speed ramps at 1500 u/s^2 to walk 250.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.forward);
    player.step(tick, dt, a);
    CHECK(player.on_floor());
    CHECK(near(25.0f, player.velocity.length()));
    for (int i = 0; i < 29; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(250.0f, player.velocity.length()));
    CHECK(near(0.0f, player.velocity.y));
    CHECK(player.position.z < -50.0f);
    CHECK(near(75.0f, player.eye));

    // Running lifts only the forward cap.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.forward) | mask(a.run);
    for (int i = 0; i < 30; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(400.0f, player.velocity.length()));

    // Back at walk speed.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.back);
    for (int i = 0; i < 30; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(250.0f, player.velocity.z));

    // A strafe has its own pair, and the run one is 310.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.right);
    for (int i = 0; i < 30; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(210.0f, player.velocity.x));
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.right) | mask(a.run);
    for (int i = 0; i < 30; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(310.0f, player.velocity.x));

    // TURN LEFT ramps the yaw; with SLIDE held it sidesteps instead.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.turn_left);
    player.step(tick, dt, a);
    CHECK(player.yaw > 0.0f);
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick.down = mask(a.turn_left) | mask(a.slide);
    for (int i = 0; i < 30; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(0.0f, player.yaw));
    CHECK(near(-210.0f, player.velocity.x));

    // Mouse look: DOS's 0.176 deg a pixel; the pitch clamps.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    settle();
    tick = TickInput{};
    tick.look_x = 10.0f;
    player.step(tick, dt, a);
    CHECK(near(-10.0f * PlayerController::mouse_radians, player.yaw, 1e-5f));
    tick = TickInput{};
    tick.look_y = -100000.0f;
    player.step(tick, dt, a);
    CHECK(near(PlayerController::pitch_max, player.pitch));
}

void player_jump_and_crouch_test() {
    CollisionWorld world;
    TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);

    const PlayerActions a = player_actions();
    PlayerController player(world);
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    TickInput tick;
    for (int i = 0; i < 3; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(player.on_floor());

    tick.down = mask(a.jump);
    player.step(tick, dt, a);
    CHECK(near(177.0f, player.velocity.y));
    CHECK(!player.on_floor());

    tick = TickInput{};
    player.step(tick, dt, a);
    CHECK(near(177.0f - 392.0f * dt, player.velocity.y));

    // Crouch lowers the eye at 100 u/s and blocks the full-height jump.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    tick = TickInput{};
    for (int i = 0; i < 3; ++i) {
        player.step(tick, dt, a);
    }
    tick.down = mask(a.crouch);
    player.step(tick, dt, a);
    CHECK(near(75.0f - 100.0f * dt, player.eye));
    for (int i = 0; i < 30; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(35.0f, player.eye));
    tick.down = mask(a.crouch) | mask(a.jump);
    player.step(tick, dt, a);
    CHECK(near(0.0f, player.velocity.y));
}

void player_noclip_test() {
    CollisionWorld world;
    const PlayerActions a = player_actions();
    PlayerController player(world);
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    player.noclip = true;
    TickInput tick;
    tick.down = mask(a.forward);
    player.step(tick, dt, a);
    CHECK(near(-3500.0f * dt, player.position.z));
    CHECK(near(0.0f, player.velocity.length()));
    CHECK(!player.on_floor());

    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    tick.down = mask(a.forward) | mask(a.run) | mask(a.jump);
    player.step(tick, dt, a);
    CHECK(near(3500.0f * 2.5f * dt, player.position.length()));
}

void player_fall_damage_test() {
    CollisionWorld world;
    TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);

    const PlayerActions a = player_actions();
    PlayerController player(world);
    player.place(Vec3{0.0f, 1200.0f, 0.0f}, 0.0f, 0.0f, 75.0f);
    TickInput tick;
    float landed = 0.0f;
    for (int i = 0; i < 300 && landed == 0.0f; ++i) {
        player.step(tick, dt, a);
        if (player.landed_speed() > 0.0f) {
            landed = player.landed_speed();
            CHECK(player.on_floor());
        }
    }
    CHECK(landed > 396.0f);
    CHECK(near((landed - 396.0f) * (1113.0f / 256.0f), player.fall_damage,
               0.01f));
    // The landing flag is one tick only.
    player.step(tick, dt, a);
    CHECK(near(0.0f, player.landed_speed()));
}

void player_step_up_test() {
    CollisionWorld world;
    TriangleGrid step = step_grid(60.0f, -100.0f);
    world.add(step);

    const PlayerActions a = player_actions();
    PlayerController player(world);
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    TickInput tick;
    tick.down = mask(a.forward);
    for (int i = 0; i < 300; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(player.on_floor());
    CHECK(near(60.0f, player.position.y, 0.5f));
    CHECK(player.position.z < -100.0f);
}

void player_floor_snap_and_contact_test() {
    CollisionWorld world;
    TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);

    const PlayerActions a = player_actions();
    PlayerController player(world);
    player.spawn(Vec3{0.0f, 100.0f, 0.0f}, 0.0f);
    // A mover's report: standing, 100 above the floor, which snaps up to 150.
    player.set_contact(true, 42);
    CHECK(player.on_floor());
    CHECK_EQ(42, player.floor_owner());
    CHECK(player.floor_normal().y == 1.0f);
    TickInput tick;
    player.step(tick, dt, a);
    CHECK(player.on_floor());
    CHECK(near(0.25f, player.position.y, 0.01f));
    player.step(tick, dt, a);
    CHECK(near(0.25f, player.position.y, 0.01f));

    player.set_contact(false, 42, Vec3{0.0f, 1.0f, 0.0f});
    CHECK(!player.on_floor());
    CHECK_EQ(-1, player.floor_owner());
}

void player_water_test() {
    CollisionWorld world;
    TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);

    const PlayerActions a = player_actions();
    PlayerController player(world);
    TickInput tick;

    // Wading halves the caps.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    player.water_surface = 10.0f;
    CHECK(player.wading());
    CHECK(!player.submerged());
    for (int i = 0; i < 3; ++i) {
        player.step(tick, dt, a);
    }
    tick.down = mask(a.forward);
    for (int i = 0; i < 60; ++i) {
        player.step(tick, dt, a);
    }
    CHECK(near(125.0f, player.velocity.length()));

    // Submerged: the jump drops to 100 and gravity to 150.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    player.water_surface = 80.0f;
    CHECK(player.submerged());
    tick = TickInput{};
    for (int i = 0; i < 3; ++i) {
        player.step(tick, dt, a);
    }
    tick.down = mask(a.jump);
    player.step(tick, dt, a);
    CHECK(near(100.0f, player.velocity.y));
    tick = TickInput{};
    player.step(tick, dt, a);
    CHECK(near(100.0f - 150.0f * dt, player.velocity.y));

    // Submerged halves the mouse look.
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    tick = TickInput{};
    tick.look_x = 10.0f;
    player.step(tick, dt, a);
    CHECK(near(-10.0f * PlayerController::mouse_radians * 0.5f, player.yaw,
               1e-5f));
}

class TestMover : public PlayerMover {
public:
    void step(PlayerController& body, const TickInput& tick, float seconds,
              const PlayerActions& actions) override {
        (void)tick;
        (void)seconds;
        (void)actions;
        ++calls;
        body.position = Vec3{7.0f, 3.0f, 7.0f};
        body.eye = 40.0f;
    }

    int calls = 0;
};

void player_mover_test() {
    CollisionWorld world;
    const PlayerActions a = player_actions();
    PlayerController player(world);
    TestMover mover;
    player.mover = &mover;
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    TickInput tick;
    tick.down = mask(a.forward);
    player.step(tick, dt, a);
    CHECK_EQ(1, mover.calls);
    CHECK(near(7.0f, player.position.x));
    CHECK(near(3.0f, player.position.y));
    CHECK(near(40.0f, player.eye));

    // Noclip still flies; the mover is not asked.
    player.noclip = true;
    player.spawn(Vec3{0.0f, 0.0f, 0.0f}, 0.0f);
    player.step(tick, dt, a);
    CHECK_EQ(1, mover.calls);
    CHECK(player.position.z < 0.0f);
}

}  // namespace

TEST_SUITE("player") {

TEST_CASE("player: player direction and view test") {
    player_direction_and_view_test();
}

TEST_CASE("player: player walk test") {
    player_walk_test();
}

TEST_CASE("player: player jump and crouch test") {
    player_jump_and_crouch_test();
}

TEST_CASE("player: player noclip test") {
    player_noclip_test();
}

TEST_CASE("player: player fall damage test") {
    player_fall_damage_test();
}

TEST_CASE("player: player step up test") {
    player_step_up_test();
}

TEST_CASE("player: player floor snap and contact test") {
    player_floor_snap_and_contact_test();
}

TEST_CASE("player: player water test") {
    player_water_test();
}

TEST_CASE("player: player mover test") {
    player_mover_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
