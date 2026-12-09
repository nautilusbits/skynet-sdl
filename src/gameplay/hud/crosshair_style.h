#pragma once

// Port of SkyNet.Game/Hud/CrosshairStyle.cs: DISPLAY's CROSSHAIR on foot.

#include <array>
#include <string_view>

namespace skynet::hud {

/// The port's own cross (CURRENT), DOS's MDMAIM.IMG (aim table 0x443ca), a
/// centre dot, or four short lines round a gap. The vehicles keep
/// CROSHAIR.IMG.
enum class CrosshairStyle { Current, Dos, Dot, Cross };

/// CROSSHAIR's steps and box text.
struct Crosshairs {
    static constexpr std::array<std::string_view, 4> names{
        "CURRENT", "DOS", "DOT", "CROSS"};

    /// The next style, wrapping: CURRENT -> DOS -> DOT -> CROSS -> CURRENT
    /// (negative steps back).
    static constexpr CrosshairStyle step(CrosshairStyle style, int step) {
        const int n = static_cast<int>(names.size());
        return static_cast<CrosshairStyle>(
            ((static_cast<int>(style) + step) % n + n) % n);
    }

    static constexpr std::string_view name(CrosshairStyle style) {
        return names[static_cast<std::size_t>(style)];
    }
};

}  // namespace skynet::hud
