// ChaseCamera: a network demo's chase camera, glided and kept out of walls.

#include <cmath>

#include "net/chase_camera.h"
#include "retroeng/core/math.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

using retroeng::Vec3;
using skynet::net::ChaseCamera;

constexpr float tick = 1.0f / 60.0f;
constexpr float distance = 200.0f;
constexpr float tolerance = 1e-3f;

/// Open ground: the full distance.
float open(const Vec3&, const Vec3&, float d) { return d; }

/// The camera's reach from the head.
float reach(const ChaseCamera::Shot& shot, const Vec3& head) {
    return retroeng::distance(shot.eye, head);
}

// The first step snaps behind the body at the full distance.
void test_first_step_snaps() {
    ChaseCamera camera;
    const Vec3 head{100.0f, 50.0f, 0.0f};
    const ChaseCamera::Shot shot =
        camera.step(tick, ChaseCamera::Target{head, 1.0f, distance}, open);
    CHECK(std::fabs(shot.yaw - 1.0f) < tolerance);
    CHECK(std::fabs(reach(shot, head) - distance) < tolerance);
    CHECK(shot.eye.y > head.y);  // above: it looks down
}

// A turn is followed smoothly, the short way round past +-pi.
void test_turn_glides() {
    ChaseCamera camera;
    const Vec3 head{0.0f, 0.0f, 0.0f};
    camera.step(tick, ChaseCamera::Target{head, 3.0f, distance}, open);
    const ChaseCamera::Shot shot =
        camera.step(tick, ChaseCamera::Target{head, -3.0f, distance}, open);
    // From 3 toward -3 the short way is up through pi, not down through 0.
    CHECK(std::fabs(shot.yaw) > 3.0f);

    ChaseCamera::Shot later = shot;
    for (int i = 0; i < 120; ++i) {
        later = camera.step(tick, ChaseCamera::Target{head, -3.0f, distance},
                            open);
    }
    CHECK(std::fabs(later.yaw + 3.0f) < 0.01f);
}

// A wall pulls the camera in at once; clear again it lets out gently.
void test_wall_pulls_in() {
    ChaseCamera camera;
    const Vec3 head{0.0f, 0.0f, 0.0f};
    camera.step(tick, ChaseCamera::Target{head, 0.0f, distance}, open);

    const auto wall = [](const Vec3&, const Vec3&, float) { return 60.0f; };
    const ChaseCamera::Shot in =
        camera.step(tick, ChaseCamera::Target{head, 0.0f, distance}, wall);
    CHECK(std::fabs(reach(in, head) - 60.0f) < tolerance);

    const ChaseCamera::Shot out =
        camera.step(tick, ChaseCamera::Target{head, 0.0f, distance}, open);
    CHECK(reach(out, head) > 60.0f);
    CHECK(reach(out, head) < distance - 50.0f);
}

// A respawn far away and reset() snap instead of gliding.
void test_jump_snaps() {
    ChaseCamera camera;
    camera.step(tick, ChaseCamera::Target{Vec3{}, 0.0f, distance}, open);
    const Vec3 far{5000.0f, 0.0f, 0.0f};
    const ChaseCamera::Shot shot =
        camera.step(tick, ChaseCamera::Target{far, 2.0f, distance}, open);
    CHECK(std::fabs(shot.yaw - 2.0f) < tolerance);

    camera.reset();
    const ChaseCamera::Shot again =
        camera.step(tick, ChaseCamera::Target{far, -1.0f, distance}, open);
    CHECK(std::fabs(again.yaw + 1.0f) < tolerance);
}

}  // namespace

TEST_SUITE("chase_camera") {

TEST_CASE("chase_camera: first step snaps") { test_first_step_snaps(); }

TEST_CASE("chase_camera: turn glides") { test_turn_glides(); }

TEST_CASE("chase_camera: wall pulls in") { test_wall_pulls_in(); }

TEST_CASE("chase_camera: jump snaps") { test_jump_snaps(); }

}  // TEST_SUITE

}  // namespace skynet_tests
