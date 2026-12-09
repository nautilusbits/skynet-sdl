#pragma once

// Port of SkyNet.Game/Campaign/FullPickups.cs: FULL PICKUPS (issue #25). TAKE
// consumes every item as DOS does, even when it gives nothing; LEAVE leaves
// health, armour and ammo on the ground while that stat is full. A weapon is
// always taken: guns share pools, so a full pool must not keep a new gun out
// of reach.

#include <string_view>

namespace skynet::campaign {

enum class FullPickups { Take, Leave };

/// The name of `rule` as the demos and the settings write it ("Take").
constexpr std::string_view full_pickups_name(FullPickups rule) {
    return rule == FullPickups::Leave ? "Leave" : "Take";
}

/// The value of `name` (as written: "Take", "Leave"); false when it names
/// none.
constexpr bool parse_full_pickups(std::string_view name, FullPickups& into) {
    if (name == "Take") {
        into = FullPickups::Take;
        return true;
    }
    if (name == "Leave") {
        into = FullPickups::Leave;
        return true;
    }
    return false;
}

}  // namespace skynet::campaign
