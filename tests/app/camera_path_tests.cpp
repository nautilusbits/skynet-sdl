// CameraPath: --camera-path's keys and the spline through them.

#include <cmath>
#include <stdexcept>

#include "app/camera_path.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

using skynet::app::CameraPath;
using skynet::app::CameraPose;

constexpr float tolerance = 1e-4f;

bool near(float a, float b) { return std::fabs(a - b) < tolerance; }

// Comments and blank lines are skipped; the keys come back sorted by time.
void test_parse_sorts_keys() {
    const CameraPath path = CameraPath::parse(
        "# t x y z yaw pitch\n"
        "\n"
        "4  10 20 30 90 -5   # second\n"
        "0  0 0 0 0 0\n");
    CHECK_EQ(std::size_t{2}, path.keys().size());
    CHECK(near(0.0f, path.keys()[0].seconds));
    CHECK(near(30.0f, path.keys()[1].pose.eye.z));
}

// A short or long line is refused, as is a file without keys.
void test_parse_rejects_bad_lines() {
    bool short_thrown = false;
    try {
        CameraPath::parse("0 1 2 3 4\n");
    } catch (const std::invalid_argument&) {
        short_thrown = true;
    }
    CHECK(short_thrown);

    bool long_thrown = false;
    try {
        CameraPath::parse("0 1 2 3 4 5 6\n");
    } catch (const std::invalid_argument&) {
        long_thrown = true;
    }
    CHECK(long_thrown);

    bool empty_thrown = false;
    try {
        CameraPath::parse("# nothing\n");
    } catch (const std::invalid_argument&) {
        empty_thrown = true;
    }
    CHECK(empty_thrown);
}

// The keys are passed through, the ends held, the middle between them.
void test_at_passes_keys() {
    const CameraPath path = CameraPath::parse(
        "0 0 0 0 0 0\n"
        "2 100 0 0 40 10\n"
        "4 200 0 0 80 0\n"
        "6 300 0 0 120 0\n");

    const CameraPose before = path.at(-1.0f);
    CHECK(near(0.0f, before.eye.x));
    const CameraPose key = path.at(2.0f);
    CHECK(near(100.0f, key.eye.x));
    CHECK(near(40.0f, key.yaw));
    const CameraPose after = path.at(9.0f);
    CHECK(near(300.0f, after.eye.x));

    // Evenly spaced keys on a line: the spline stays on it.
    const CameraPose half = path.at(3.0f);
    CHECK(near(150.0f, half.eye.x));
    CHECK(near(60.0f, half.yaw));
}

}  // namespace

TEST_SUITE("camera_path") {

TEST_CASE("camera_path: parse sorts keys") { test_parse_sorts_keys(); }

TEST_CASE("camera_path: parse rejects bad lines") {
    test_parse_rejects_bad_lines();
}

TEST_CASE("camera_path: at passes keys") { test_at_passes_keys(); }

}  // TEST_SUITE

}  // namespace skynet_tests
