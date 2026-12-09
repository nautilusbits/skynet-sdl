// Ports PlayerControllerTests' C# 1.2-1.6 additions: DOS's ledge grab in the
// air (#28) and the late-latched mouse view (#51).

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
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::player::PlayerActions;
using skynet::player::PlayerController;

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr float half = 500.0f;

bool near(float expected, float actual, float tolerance) {
    return std::fabs(expected - actual) <= tolerance;
}

/// A quad's two triangles, corners in order.
void quad(std::vector<Triangle>& out, const Vec3& a, const Vec3& b,
          const Vec3& c, const Vec3& d) {
    out.push_back(Triangle{a, b, c, -1});
    out.push_back(Triangle{a, c, d, -1});
}

/// A platform (y 0, z >= -40), a pit (y -200), then a shelf `top` up from
/// z = -100 reaching down to `under`: by default a 10-unit slab like MAP.051's
/// well, with nothing under it to stand on.
TriangleGrid shelf(float top = 58.0f, float under = 48.0f) {
    std::vector<Triangle> t;
    quad(t, {-half, 0, half}, {half, 0, half}, {half, 0, -40}, {-half, 0, -40});
    quad(t, {-half, -200, -40}, {half, -200, -40}, {half, 0, -40},
         {-half, 0, -40});
    quad(t, {-half, -200, -half}, {half, -200, -half}, {half, -200, half},
         {-half, -200, half});
    quad(t, {-half, under, -100}, {half, under, -100}, {half, top, -100},
         {-half, top, -100});
    quad(t, {-half, top, -100}, {half, top, -100}, {half, top, -400},
         {-half, top, -400});
    quad(t, {-half, under, -400}, {half, under, -400}, {half, under, -100},
         {-half, under, -100});
    return TriangleGrid(std::move(t));
}

PlayerActions actions() {
    PlayerActions a;
    a.forward = 0;
    a.run = 1;
    a.jump = 2;
    return a;
}

/// Runs at -Z off the platform, jumping once past z -30; stops once landed
/// after the jump when `until_landed`.
void run_and_jump(PlayerController& player, bool until_landed) {
    const PlayerActions a = actions();
    bool jumped = false;
    for (int i = 0; i < 120 && !(until_landed && jumped && player.on_floor());
         ++i) {
        const bool jump = !jumped && player.position.z < -30.0f;
        jumped = jumped || jump;
        TickInput tick;
        tick.down = TickInput::bit(a.forward) | TickInput::bit(a.run) |
                    (jump ? TickInput::bit(a.jump) : 0);
        player.step(tick, dt, a);
    }
    CHECK(jumped);
}

void settle(PlayerController& player, int ticks) {
    const PlayerActions a = actions();
    for (int i = 0; i < ticks; ++i) {
        player.step(TickInput{}, dt, a);
    }
}

// DOS (FUN_0012b18c, 0x12b6c0): a body not rising steps onto a walkable floor
// up to 25 above its feet; apex ~41 + 25 reaches the 58 shelf.
void running_jump_grabs_shelf_test() {
    CollisionWorld world;
    TriangleGrid grid = shelf();
    world.add(grid);
    PlayerController player(world);
    player.spawn(Vec3{}, 0.0f);
    settle(player, 3);

    run_and_jump(player, true);
    settle(player, 30);
    CHECK(near(58.0f, player.position.y, 1.0f));
    CHECK(player.on_floor());
}

// A wall to the pit floor, 70 high: 29 over the apex, past the 25 DOS steps
// onto.
void shelf_too_high_test() {
    CollisionWorld world;
    TriangleGrid grid = shelf(70.0f, -200.0f);
    world.add(grid);
    PlayerController player(world);
    player.spawn(Vec3{}, 0.0f);
    settle(player, 3);

    run_and_jump(player, false);
    CHECK(player.position.y < 0.0f);
}

// #51: the drawn view takes the mouse at once (the last tick's motion whole,
// the motion not yet ticked on top); the next tick turns by that motion, so the
// view does not jump back.
void view_shows_mouse_before_tick_test() {
    CollisionWorld world;
    TriangleGrid grid = shelf();
    world.add(grid);
    const PlayerActions a = actions();
    PlayerController player(world);
    player.spawn(Vec3{}, 0.0f);
    settle(player, 3);

    TickInput tick;
    tick.look_x = 100.0f;
    tick.look_y = 40.0f;
    player.step(tick, dt, a);
    const auto shown = player.view(0.25f, Vec2{50.0f, 20.0f});
    CHECK(near(player.yaw - 50.0f * PlayerController::mouse_radians, shown.yaw,
               1e-5f));
    CHECK(near(player.pitch - 20.0f * PlayerController::mouse_radians,
               shown.pitch, 1e-5f));

    tick.look_x = 50.0f;
    tick.look_y = 20.0f;
    player.step(tick, dt, a);
    const auto next = player.view(0.0f);
    CHECK(near(shown.yaw, next.yaw, 1e-5f));
    CHECK(near(shown.pitch, next.pitch, 1e-5f));
}

// #85: far from the world's origin the drawn view still turns by each small
// motion (a target of eye + direction rounds to 1/256 unit there: steps of
// 0.2 degrees).
void far_view_turns_smoothly_test() {
    CollisionWorld world;
    PlayerController player(world);
    player.spawn(Vec3{60000.0f, 500.0f, -60000.0f}, 0.3f);

    constexpr float counts = 0.1f;
    constexpr float turn = counts * PlayerController::mouse_radians;
    for (int i = 0; i < 50; ++i) {
        const Vec2 look{static_cast<float>(i) * counts, 0.0f};
        const auto view = player.view(1.0f, look);
        const Vec3 ahead = PlayerController::direction(view.yaw, view.pitch);
        const Vec3 drawn = -Vec3{view.view.m[2], view.view.m[6],
                                 view.view.m[10]};
        CHECK((drawn - ahead).length() < 0.1f * turn);
    }
}

}  // namespace

TEST_SUITE("player_ledge") {

TEST_CASE("player_ledge: running jump grabs shelf test") {
    running_jump_grabs_shelf_test();
}

TEST_CASE("player_ledge: shelf too high test") {
    shelf_too_high_test();
}

TEST_CASE("player_ledge: view shows mouse before tick test") {
    view_shows_mouse_before_tick_test();
}

TEST_CASE("player_ledge: far view turns smoothly test") {
    far_view_turns_smoothly_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
