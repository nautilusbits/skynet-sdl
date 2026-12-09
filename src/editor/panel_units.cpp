#include "editor/panel_units.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace skynet::editor::panel_units {

namespace {

/// DOS angles: 2048 units a turn.
constexpr double degrees_per_unit = 360.0 / 2048.0;

}  // namespace

double shown(PanelUnit unit, int stored) {
    switch (unit) {
        case PanelUnit::Degrees:
            return static_cast<double>(stored) * degrees_per_unit;
        case PanelUnit::Height:
            return -static_cast<double>(stored);
        default:
            return static_cast<double>(stored);
    }
}

std::optional<int> edited(PanelUnit unit, int before, double value) {
    double stored = value;
    if (unit == PanelUnit::Degrees) {
        stored = value / degrees_per_unit;
    } else if (unit == PanelUnit::Height) {
        stored = -value;
    }

    // Clamped before rounding: a typed 1e30 stays an int (INT_MIN + 1 keeps
    // a height's negation in range).
    constexpr double lowest = static_cast<double>(INT_MIN) + 1.0;
    constexpr double highest = static_cast<double>(INT_MAX);
    const int result = static_cast<int>(
        std::lround(std::clamp(std::isfinite(stored) ? stored : 0.0, lowest,
                               highest)));
    if (result == before) {
        return std::nullopt;
    }
    return result;
}

}  // namespace skynet::editor::panel_units
