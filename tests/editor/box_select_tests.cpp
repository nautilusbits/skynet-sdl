// Box select (Shift+drag in the view): what shows inside the rectangle and
// how it joins or leaves the selection.

#include "support/test_support.h"

#include <optional>
#include <set>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "editor/box_select.h"
#include "editor/view_area.h"

namespace skynet_tests {
namespace {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::editor::PickTarget;
using skynet::editor::BoxMode;
using skynet::editor::BoxRect;
using skynet::editor::ViewArea;
namespace box_select = skynet::editor::box_select;

constexpr float fov = 1.0f;
/// The draw distance: everything above is nearer.
constexpr float far = 1000.0f;

ViewArea area_of() {
    ViewArea area;
    area.size = Vec2{800.0f, 600.0f};
    return area;
}

/// The camera at the origin looking down -z.
Mat4 view_of() {
    return Mat4::create_look_at(Vec3{0.0f, 0.0f, 0.0f},
                                Vec3{0.0f, 0.0f, -1.0f}, Vec3::unit_y());
}

void projects_back_onto_its_ray() {
    const ViewArea area = area_of();
    const Mat4 view = view_of();
    for (const Vec2 point : {Vec2{400.0f, 300.0f}, Vec2{10.0f, 590.0f},
                             Vec2{700.0f, 50.0f}}) {
        const Vec3 world = area.ray(view, fov, point).at(500.0f);
        const std::optional<Vec2> back =
            box_select::project(area, view, fov, world);
        REQUIRE(back.has_value());
        CHECK(back->x == doctest::Approx(point.x).epsilon(0.001));
        CHECK(back->y == doctest::Approx(point.y).epsilon(0.001));
    }

    // Behind the camera: nowhere in the view.
    CHECK(!box_select::project(area, view, fov, Vec3{0.0f, 0.0f, 50.0f}));
}

void hits_by_centre() {
    const ViewArea area = area_of();
    const Mat4 view = view_of();
    const Vec3 half{8.0f, 8.0f, 8.0f};
    const std::vector<PickTarget> targets = {
        PickTarget::around(10, Vec3{0.0f, 0.0f, -300.0f}, half),
        PickTarget::around(20, Vec3{200.0f, 0.0f, -300.0f}, half),
        PickTarget::around(30, Vec3{0.0f, 0.0f, 300.0f}, half),
        PickTarget::around(40, Vec3{5.0f, 5.0f, -300.0f}, half),
    };

    // A box round the middle: the centred ones, not the one off to the right
    // nor the one behind; a skipped (hidden) one stays out.
    const BoxRect middle =
        BoxRect::of(Vec2{450.0f, 250.0f}, Vec2{350.0f, 350.0f});
    CHECK(box_select::hits(targets, {}, middle, area, view, fov, far) ==
          std::vector<int>{10, 40});
    CHECK(box_select::hits(targets, {40}, middle, area, view, fov, far) ==
          std::vector<int>{10});

    const BoxRect whole = BoxRect::of(Vec2{0.0f, 0.0f}, Vec2{800.0f, 600.0f});
    CHECK(box_select::hits(targets, {}, whole, area, view, fov, far) ==
          std::vector<int>{10, 20, 40});

    // Past the draw distance: not drawn, not selected.
    CHECK(box_select::hits(targets, {}, whole, area, view, fov, 250.0f).empty());
    const std::vector<PickTarget> far_one = {
        PickTarget::around(50, Vec3{0.0f, 0.0f, -1500.0f}, half)};
    CHECK(box_select::hits(far_one, {}, whole, area, view, fov, far).empty());
}

void merges_into_the_selection() {
    // Add keeps the primary first and appends the new ones once.
    CHECK(box_select::merge({5, 7}, {7, 9, 11}, BoxMode::Add) ==
          std::vector<int>{5, 7, 9, 11});
    CHECK(box_select::merge({}, {3, 4}, BoxMode::Add) ==
          std::vector<int>{3, 4});
    // Remove takes out only what the box holds; the next one becomes primary.
    CHECK(box_select::merge({5, 7, 9}, {5, 9, 12}, BoxMode::Remove) ==
          std::vector<int>{7});
    CHECK(box_select::merge({5}, {5}, BoxMode::Remove).empty());
    // Replace (a plain drag): what the box holds, nothing else.
    CHECK(box_select::merge({5, 7}, {9, 7}, BoxMode::Replace) ==
          std::vector<int>{9, 7});
}

}  // namespace

TEST_SUITE("box_select") {

TEST_CASE("box_select: a projected point lies on its pick ray") {
    projects_back_onto_its_ray();
}

TEST_CASE("box_select: entities hit by their centre") {
    hits_by_centre();
}

TEST_CASE("box_select: add and remove merge into the selection") {
    merges_into_the_selection();
}

}  // TEST_SUITE

}  // namespace skynet_tests
