// The view gizmo's axes as the camera turns (yaw, pitch, straight up), and
// the FLAT look's shading: floors brighter than walls, either side alike, a
// faceted copy per triangle.

#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <vector>

#include "retroeng/render/vertex.h"
#include "editor/flat_shade.h"
#include "editor/view_gizmo.h"

namespace skynet_tests {
namespace {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Vertex;
using skynet::editor::AxisEnd;
using skynet::editor::Facing;
using skynet::editor::FlatShade;
using skynet::editor::GizmoAxis;
using skynet::editor::ViewGizmo;

constexpr float half_pi = 1.57079632679f;
constexpr float near_enough = 1e-4f;

/// The end `end` of axis `axis` among `axes`.
GizmoAxis find(const std::array<GizmoAxis, 6>& axes, int axis, AxisEnd end) {
    for (const GizmoAxis& a : axes) {
        if (a.axis == axis && a.end == end) {
            return a;
        }
    }
    FAIL("axis missing");
    return {};
}

void check_screen(const GizmoAxis& a, float x, float y, float depth) {
    CHECK(std::abs(a.screen.x - x) < near_enough);
    CHECK(std::abs(a.screen.y - y) < near_enough);
    CHECK(std::abs(a.depth - depth) < near_enough);
}

}  // namespace

TEST_SUITE("view_look") {

TEST_CASE("view_look: gizmo looking down -Z: X right, Y up, Z at the eye") {
    const auto axes = ViewGizmo::axes(0.0f, 0.0f);
    check_screen(find(axes, 0, AxisEnd::Positive), 1.0f, 0.0f, 0.0f);
    check_screen(find(axes, 1, AxisEnd::Positive), 0.0f, -1.0f, 0.0f);
    check_screen(find(axes, 2, AxisEnd::Positive), 0.0f, 0.0f, -1.0f);
    check_screen(find(axes, 0, AxisEnd::Negative), -1.0f, 0.0f, 0.0f);

    // Far to near: -Z (away) first, +Z (at the eye) last.
    CHECK(axes.front().axis == 2);
    CHECK(axes.front().end == AxisEnd::Negative);
    CHECK(axes.back().axis == 2);
    CHECK(axes.back().end == AxisEnd::Positive);
}

TEST_CASE("view_look: gizmo turned left a quarter: +Z to the left") {
    // Yaw +90 deg looks down -X.
    const auto axes = ViewGizmo::axes(half_pi, 0.0f);
    check_screen(find(axes, 2, AxisEnd::Positive), -1.0f, 0.0f, 0.0f);
    check_screen(find(axes, 0, AxisEnd::Positive), 0.0f, 0.0f, -1.0f);
    check_screen(find(axes, 1, AxisEnd::Positive), 0.0f, -1.0f, 0.0f);
}

TEST_CASE("view_look: gizmo looking straight down: -Z up the screen") {
    const auto axes = ViewGizmo::axes(0.0f, -half_pi);
    check_screen(find(axes, 1, AxisEnd::Positive), 0.0f, 0.0f, -1.0f);
    check_screen(find(axes, 0, AxisEnd::Positive), 1.0f, 0.0f, 0.0f);
    check_screen(find(axes, 2, AxisEnd::Negative), 0.0f, -1.0f, 0.0f);
}

TEST_CASE("view_look: flat shade: floor > X wall > Z wall, sides alike") {
    const float floor = FlatShade::level(Vec3{0.0f, 1.0f, 0.0f});
    const float x_wall = FlatShade::level(Vec3{1.0f, 0.0f, 0.0f});
    const float z_wall = FlatShade::level(Vec3{0.0f, 0.0f, 1.0f});
    CHECK(floor > x_wall);
    CHECK(x_wall > z_wall);
    CHECK(z_wall > FlatShade::ambient);
    CHECK(floor <= 1.0f);
    CHECK_EQ(floor, FlatShade::level(Vec3{0.0f, -1.0f, 0.0f}));
    CHECK_EQ(FlatShade::ambient, FlatShade::level(Vec3{}));
    // The ground's back: no light.
    CHECK_EQ(FlatShade::ambient,
             FlatShade::level(Vec3{0.0f, -1.0f, 0.0f}, Facing::FrontOnly));
    // Not normalised: the same grey.
    CHECK(std::abs(floor - FlatShade::level(Vec3{0.0f, 7.0f, 0.0f})) <
          near_enough);
}

TEST_CASE("view_look: flat shade: one grey per triangle, bad ones dropped") {
    const std::vector<Vertex> corners = {
        Vertex{Vec3{0.0f, 0.0f, 0.0f}, Vec2{}},
        Vertex{Vec3{1.0f, 0.0f, 0.0f}, Vec2{}},
        Vertex{Vec3{0.0f, 0.0f, 1.0f}, Vec2{}},
        Vertex{Vec3{0.0f, 1.0f, 0.0f}, Vec2{}},
    };
    // A floor, an X wall, a triangle naming a missing corner.
    const std::vector<std::uint32_t> indices = {0, 2, 1, 0, 2, 3, 0, 1, 9};
    const std::vector<Vertex> faces = FlatShade::faces(corners, indices);
    REQUIRE_EQ(6u, faces.size());

    const std::uint32_t floor =
        FlatShade::colour(FlatShade::level(Vec3{0.0f, 1.0f, 0.0f}));
    const std::uint32_t wall =
        FlatShade::colour(FlatShade::level(Vec3{1.0f, 0.0f, 0.0f}));
    for (int i = 0; i < 3; ++i) {
        CHECK_EQ(floor, faces[static_cast<std::size_t>(i)].colour);
        CHECK_EQ(wall, faces[static_cast<std::size_t>(i + 3)].colour);
    }
    CHECK(faces[4].position == corners[2].position);
    // Opaque grey.
    CHECK_EQ(0xFFu, floor >> 24);
    CHECK_EQ(floor & 0xFFu, (floor >> 8) & 0xFFu);
}

TEST_CASE("view_look: flat shade: smooth ground by its corner normals") {
    std::vector<Vertex> ground = {
        Vertex{Vec3{}, Vec2{}, Vertex::white,
               Vertex::pack_normal(Vec3{1.0f, 0.0f, 0.0f})},
        Vertex{Vec3{}, Vec2{}},
    };
    FlatShade::smooth(ground);
    const Vec3 east{1.0f, 0.0f, 0.0f};
    const Vec3 up{0.0f, 1.0f, 0.0f};
    CHECK_EQ(FlatShade::colour(FlatShade::level(east, Facing::FrontOnly)),
             ground[0].colour);
    CHECK_EQ(FlatShade::colour(FlatShade::level(up, Facing::FrontOnly)),
             ground[1].colour);
}

}  // TEST_SUITE

}  // namespace skynet_tests
