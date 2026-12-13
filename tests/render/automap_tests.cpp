// Tests for the automap's data layer (C# Automap 0.45): what is seen, the
// index of a map's meshes and its window round the eye, the light's shade rows,
// the camera's orbit and the screen's bar.

#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "gameplay/automap/automap_camera.h"
#include "ui/automap/automap_index.h"
#include "ui/automap/automap_light.h"
#include "ui/automap/automap_screen.h"
#include "gameplay/automap/automap_seen.h"
#include "render/level.h"
#include "gameplay/player/player_controller.h"

namespace skynet_tests {
namespace {

using retroeng::Vec2;
using retroeng::Vec3;
using skynet::Detail;
using skynet::automap::AutomapButton;
using skynet::automap::AutomapCamera;
using skynet::automap::AutomapIndex;
using skynet::automap::AutomapInput;
using skynet::automap::AutomapKeys;
using skynet::automap::AutomapLight;
using skynet::automap::AutomapScreen;
using skynet::automap::AutomapSeen;
using skynet::automap::AutomapStyle;

bool near(float a, float b, float epsilon = 1e-4f) {
    return std::abs(a - b) < epsilon;
}

void test_seen() {
    AutomapSeen seen;
    CHECK(seen.empty());
    CHECK_EQ(0, seen.count());

    CHECK(seen.mark(120));
    CHECK(!seen.mark(120));  // already there
    CHECK(seen.mark(40));
    CHECK(seen.contains(40));
    CHECK(!seen.contains(41));
    CHECK_EQ(2, seen.count());

    // Sorted, so the same game saves to the same bytes.
    const std::vector<int> saved = seen.save();
    CHECK_EQ(static_cast<std::size_t>(2), saved.size());
    if (saved.size() == 2) {
        CHECK_EQ(40, saved[0]);
        CHECK_EQ(120, saved[1]);
    }

    seen.clear();
    CHECK(seen.empty());
    seen.restore({7, 3, 7});
    CHECK_EQ(2, seen.count());
    CHECK(seen.contains(3));
}

void test_light() {
    // The light comes mostly from above: a face looking up is brighter than one
    // looking down, and neither is past the table's last row.
    const std::uint8_t up = AutomapLight::shade(Vec3{0.0f, 1.0f, 0.0f});
    const std::uint8_t down = AutomapLight::shade(Vec3{0.0f, -1.0f, 0.0f});
    CHECK(up > down);
    CHECK(down <= static_cast<std::uint8_t>(AutomapLight::ambient_row()));
    // A face straight at the light is full (0.5 + 0.75 clamps to 1: row 63).
    CHECK_EQ(63, static_cast<int>(up));

    // A normal of zero counts as facing the light.
    CHECK_EQ(static_cast<int>(up),
             static_cast<int>(AutomapLight::shade(Vec3::zero())));

    // The rows: 0 at no light, 63 at full.
    CHECK_EQ(0, AutomapLight::row_of(0.0f));
    CHECK_EQ(63, AutomapLight::row_of(1.0f));
    CHECK_EQ(63, AutomapLight::row_of(4.0f));  // clamped

    // RENDER DETAIL: textured at HIGH, one colour a texture below it.
    CHECK(AutomapLight::style_of(Detail::High) == AutomapStyle::Textured);
    CHECK(AutomapLight::style_of(Detail::Medium) == AutomapStyle::Flat);
    CHECK(AutomapLight::style_of(Detail::Low) == AutomapStyle::Flat);
}

void test_unlit() {
    using retroeng::render::Material;
    using retroeng::render::Shading;

    // The map's meshes and ground are built lit for the enhanced look; the
    // automap draws them by DOS's shade rows alone, unhazed, in both looks
    // (an enhanced inset has no lamps: lit, its corridors went black).
    Material lit;
    lit.shading = Shading::Lit;
    const Material drawn = AutomapLight::unlit(lit);
    CHECK(drawn.shading == Shading::Original);
    CHECK(drawn.unfogged);
}

void test_camera() {
    AutomapCamera camera;
    const Vec3 eye{100.0f, 200.0f, -300.0f};
    camera.open(eye, 0.0f, Vec3{0.0f, 0.0f, -1.0f});

    // Opening keeps the eye, level look and the first pitch; the offset is one
    // unit behind (+Z) and one above. Looking north (-Z): the eye is 0x200 south
    // (+Z) and 0x200 up.
    CHECK(near(camera.target().y, 200.0f));
    {
        const Vec3 opened = camera.eye();
        CHECK(near(opened.x, 100.0f, 1e-3f));
        CHECK(near(opened.y, 200.0f + 512.0f, 1e-3f));
        CHECK(near(opened.z, -300.0f + 512.0f, 1e-3f));
    }
    CHECK(near(camera.pitch(), AutomapCamera::start_pitch));
    CHECK(near(camera.orbit(), 0.0f));
    CHECK(near(camera.look_pitch(),
               -AutomapCamera::radians(AutomapCamera::start_pitch)));
    const Vec3 opened = camera.eye();
    CHECK(near(opened.y, 200.0f + AutomapCamera::start_distance));

    // A second opening resets the orbit but keeps the distance.
    camera.step(AutomapKeys::ZoomIn, 1.0f);
    const float zoomed = camera.distance();
    CHECK(zoomed < AutomapCamera::start_distance);
    camera.open(eye, 1.0f, Vec3{0.0f, 0.0f, -1.0f});
    CHECK(near(camera.distance(), zoomed));
    CHECK(near(camera.orbit(), 0.0f));

    // A quarter turn left (512 units = 2 s): the eye goes round to the east,
    // looking west.
    {
        AutomapCamera quarter;
        quarter.open(Vec3{100.0f, 75.0f, 200.0f}, 0.0f, Vec3{0.0f, 0.0f, -1.0f});
        quarter.step(AutomapKeys::TurnLeft, 2.0f);
        CHECK(near(quarter.orbit(), 512.0f, 1e-3f));
        CHECK(near(quarter.eye().x, 100.0f + 512.0f, 0.01f));
        CHECK(near(quarter.eye().z, 200.0f, 0.01f));
        const Vec3 look = skynet::player::PlayerController::direction(
            quarter.look_yaw(), 0.0f);
        CHECK(near(look.x, -1.0f, 1e-3f));

        // Turn right half a second: -128 units.
        quarter.step(AutomapKeys::TurnRight, 0.5f);
        CHECK(near(quarter.orbit(), 512.0f - 128.0f, 1e-3f));
    }

    // Turn left raises the orbit; the look's yaw follows it.
    camera.step(AutomapKeys::TurnLeft, 0.5f);
    CHECK(near(camera.orbit(), AutomapCamera::angle_rate * 0.5f));
    CHECK(near(camera.look_yaw(), 1.0f + AutomapCamera::radians(camera.orbit())));

    // Turn back to zero; the pitch stops in its band.
    camera.step(AutomapKeys::TurnRight, 0.5f);
    CHECK(near(camera.orbit(), 0.0f));
    camera.step(AutomapKeys::TiltUp, 100.0f);
    CHECK(near(camera.pitch(), AutomapCamera::max_pitch));
    camera.step(AutomapKeys::TiltDown, 100.0f);
    CHECK(near(camera.pitch(), AutomapCamera::min_pitch));

    // Both controls at once cancel out.
    camera.step(AutomapKeys::ZoomIn | AutomapKeys::ZoomOut, 1.0f);
    CHECK(near(camera.distance(), zoomed));

    // The distance stays within its band.
    camera.step(AutomapKeys::ZoomOut, 100.0f);
    CHECK(near(camera.distance(), AutomapCamera::max_distance));
    camera.step(AutomapKeys::ZoomIn, 100.0f);
    CHECK(near(camera.distance(), AutomapCamera::min_distance));
}

void test_screen() {
    AutomapScreen screen;
    CHECK(!screen.is_open());

    screen.open(Vec3{0.0f, 100.0f, 0.0f}, 0.0f, Vec3{0.0f, 0.0f, -1.0f});
    CHECK(screen.is_open());

    // The bar's seven buttons, left to right, and nothing outside it.
    CHECK(AutomapScreen::button_at(Vec2{10.0f, 4.0f}) ==
          AutomapButton::TurnLeft);
    CHECK(AutomapScreen::button_at(Vec2{50.0f, 4.0f}) ==
          AutomapButton::TurnRight);
    CHECK(AutomapScreen::button_at(Vec2{139.0f, 0.0f}) ==
          AutomapButton::TiltDown);
    CHECK(AutomapScreen::button_at(Vec2{300.0f, 4.0f}) ==
          AutomapButton::Exit);
    CHECK(AutomapScreen::button_at(Vec2{10.0f, 40.0f}) ==
          AutomapButton::None);
    CHECK(AutomapScreen::button_at(Vec2{-1.0f, 4.0f}) ==
          AutomapButton::None);
    CHECK(AutomapScreen::button_at(Vec2{400.0f, 4.0f}) ==
          AutomapButton::None);

    // A hovered button is lit, and holding the left button works it.
    AutomapInput input;
    input.pointer = Vec2{200.0f, 5.0f};  // the + button
    input.held = true;
    const float before = screen.camera().distance();
    screen.update(input, 1.0f);
    CHECK(screen.hovered() == AutomapButton::ZoomIn);
    CHECK(screen.camera().distance() < before);

    // EXIT closes on a click; so does Esc (close).
    input.click = true;
    input.pointer = Vec2{300.0f, 4.0f};
    screen.update(input, 0.0f);
    CHECK(!screen.is_open());

    screen.open(Vec3{}, 0.0f, Vec3{0.0f, 0.0f, -1.0f});
    input = AutomapInput{};
    input.close = true;
    screen.update(input, 0.0f);
    CHECK(!screen.is_open());
}

void test_index() {
    using skynet::formats::MapFile;
    using skynet::formats::Model3D;

    // A map with two meshes (one actor) and one sprite is not built here (the
    // format's own tests cover parsing); the index's window and the seen flags
    // are checked on the entries it is given.
    AutomapSeen seen;
    seen.mark(100);

    retroeng::physics::Box box = retroeng::physics::Box::empty();
    box.min = Vec3{-50.0f, 0.0f, -50.0f};
    box.max = Vec3{50.0f, 100.0f, 50.0f};

    AutomapIndex index({skynet::automap::AutomapEntry{100, 0, 0, box},
                        skynet::automap::AutomapEntry{200, 5, 0, box}});

    // The eye's cell is (x / 1024, -z / 1024); the reach is two cells.
    const auto near_eye = index.shown(seen, Vec3{100.0f, 0.0f, -100.0f});
    CHECK_EQ(static_cast<std::size_t>(1), near_eye.size());
    if (!near_eye.empty()) {
        CHECK_EQ(100, near_eye[0]->offset);
    }

    // The other mesh is seen nowhere: only records marked seen are shown.
    CHECK(index.shown(seen, Vec3{5.0f * 1024.0f, 0.0f, 0.0f}).empty());

    // Seen but past the reach: not shown.
    seen.mark(200);
    CHECK(index.shown(seen, Vec3{100.0f, 0.0f, -100.0f}).size() == 1);

    // An identity view holds a box in front of it, and one fully behind it is
    // out.
    retroeng::physics::Box front = box;
    front.min.z = -200.0f;
    front.max.z = -100.0f;
    CHECK(AutomapIndex::in_view(front, retroeng::Mat4::identity()));

    // A box wholly past the left edge is out (every corner's x < -w); the
    // test is a clip-space rejection, so Z alone does not decide it.
    retroeng::physics::Box far_left = box;
    far_left.min.x = 500.0f;
    far_left.max.x = 600.0f;
    CHECK(!AutomapIndex::in_view(far_left, retroeng::Mat4::identity()));
}


}  // namespace

TEST_SUITE("automap") {

TEST_CASE("automap: test seen") {
    test_seen();
}

TEST_CASE("automap: test light") {
    test_light();
}

TEST_CASE("automap: test unlit") {
    test_unlit();
}

TEST_CASE("automap: test camera") {
    test_camera();
}

TEST_CASE("automap: test screen") {
    test_screen();
}

TEST_CASE("automap: test index") {
    test_index();
}

}  // TEST_SUITE

}  // namespace skynet_tests
