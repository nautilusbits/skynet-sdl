// The panels' units: degrees and world height shown, DOS units stored, and a
// drag that ends where it began storing nothing (no undo step, no unsaved
// mark).

#include "support/test_support.h"

#include <climits>
#include <optional>

#include "editor/panel_units.h"

namespace skynet_tests {
namespace {

using skynet::editor::PanelUnit;
namespace panel_units = skynet::editor::panel_units;

}  // namespace

TEST_SUITE("panel_units") {

TEST_CASE("panel_units: degrees round-trip DOS units exactly") {
    CHECK(panel_units::shown(PanelUnit::Degrees, 512) == doctest::Approx(90.0));
    for (int units = -4096; units <= 4096; ++units) {
        const double degrees = panel_units::shown(PanelUnit::Degrees, units);
        CHECK(!panel_units::edited(PanelUnit::Degrees, units, degrees));
    }
    CHECK(*panel_units::edited(PanelUnit::Degrees, 512, 180.0) == 1024);
}

TEST_CASE("panel_units: a drag inside one unit stores nothing") {
    // 90.05 deg is 512.28 units: still 512.
    CHECK(!panel_units::edited(PanelUnit::Degrees, 512, 90.05));
    CHECK(!panel_units::edited(PanelUnit::Height, -900, 900.2));
    CHECK(!panel_units::edited(PanelUnit::Plain, 7, 7.0));
}

TEST_CASE("panel_units: height is world height, up positive") {
    CHECK(panel_units::shown(PanelUnit::Height, -900) == doctest::Approx(900.0));
    CHECK(*panel_units::edited(PanelUnit::Height, -900, 1000.0) == -1000);
}

TEST_CASE("panel_units: a huge typed value stays an int") {
    const std::optional<int> big =
        panel_units::edited(PanelUnit::Degrees, 0, 1e30);
    REQUIRE(big);
    CHECK(*big == INT_MAX);
    const std::optional<int> low =
        panel_units::edited(PanelUnit::Height, 0, 1e30);
    REQUIRE(low);
    CHECK(*low == INT_MIN + 1);
}

}  // TEST_SUITE

}  // namespace skynet_tests
