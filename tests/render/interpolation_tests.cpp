// Port of the C# port's Interpolation (its own checks: the snap guard, the
// short way round, the period).

#include "support/test_support.h"

#include <cmath>

#include "core/interpolation.h"

namespace skynet_tests {

namespace {

// Qualified: retroeng::ip::lerp(Vec3, Vec3, float) would be found by argument-
// dependent lookup too.
namespace ip = skynet::interpolation;
using skynet::interpolation::snap_distance;

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// Between the two, and the current at alpha 1.
void lerp_test() {
    const retroeng::Vec3 a{0.0f, 0.0f, 0.0f};
    const retroeng::Vec3 b{100.0f, 40.0f, -100.0f};

    CHECK(near(ip::lerp(a, b, 0.0f).x, 0.0f));
    CHECK(near(ip::lerp(a, b, 0.5f).x, 50.0f));
    CHECK(near(ip::lerp(a, b, 0.5f).y, 20.0f));
    CHECK(near(ip::lerp(a, b, 1.0f).z, -100.0f));
    // An alpha below 0 is the previous tick's place, not a step backwards.
    CHECK(near(ip::lerp(a, b, -1.0f).x, 0.0f));
}

// A move longer than the snap distance in one tick is drawn where it ends.
void snap_test() {
    const retroeng::Vec3 from{0.0f, 0.0f, 0.0f};
    const retroeng::Vec3 far{snap_distance + 1.0f, 0.0f, 0.0f};
    // A teleport, at any alpha below 1.
    CHECK(near(ip::lerp(from, far, 0.5f).x, far.x));

    const retroeng::Vec3 near_by{snap_distance - 1.0f, 0.0f, 0.0f};
    CHECK(near(ip::lerp(from, near_by, 0.5f).x, near_by.x * 0.5f));

    // A shot's own, wider guard: 3 000 u in a tick is a move there, past the
    // default 256 a jump.
    const retroeng::Vec3 fast{3000.0f, 0.0f, 0.0f};
    CHECK(near(ip::lerp(from, fast, 0.5f).x, 3000.0f));
    CHECK(near(ip::lerp(from, fast, 0.5f, 4096.0f).x, 1500.0f));
    const retroeng::Vec3 past{5000.0f, 0.0f, 0.0f};
    CHECK(near(ip::lerp(from, past, 0.5f, 4096.0f).x, past.x));
}

// An angle turns the short way round.
void angle_test() {
    // 6.2 rad to 0.1 is 0.183 forward (through 2 pi), not 6.1 back: half way is
    // 0.0084 rad past 0.
    CHECK(near(ip::lerp_angle(6.2f, 0.1f, 0.5f), 0.1f - 0.18318f * 0.5f));

    // Plain inside the turn.
    CHECK(near(ip::lerp_angle(0.0f, 1.0f, 0.5f), 0.5f));
    CHECK(near(ip::lerp_angle(0.0f, 1.0f, 1.0f), 1.0f));

    // DOS's 2048 units a turn: 2040 to 8 is 16 forward, not 2032 back; half way
    // is 2048, which is 0 (the same angle).
    const float dos = ip::lerp_angle(2040.0f, 8.0f, 0.5f, 2048.0f);
    CHECK(near(dos, 0.0f));
}

}  // namespace

TEST_SUITE("interpolation") {

TEST_CASE("interpolation: lerp test") {
    lerp_test();
}

TEST_CASE("interpolation: snap test") {
    snap_test();
}

TEST_CASE("interpolation: angle test") {
    angle_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
