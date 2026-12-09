#pragma once

// The sky's shipped assets, compiled into the binary by cmake/embed_sky.cmake:
// the enhanced night's moon (the LRO near side, 128 x 128 grey, NASA SVS 4720,
// public domain; see THIRD-PARTY-NOTICES.txt of the C# port). Empty when the
// asset is not embedded, which the moon's shading takes as an even grey.

#include <cstdint>
#include <string_view>
#include <vector>

namespace skynet::enhanced {

/// The bytes of a assets/sky asset, by file name without its extension
/// ("moon_near_side"); empty when it is not embedded.
std::vector<std::uint8_t> sky_asset(std::string_view name);

/// The night moon's near side: 128 x 128 grey, row 0 at the north. Empty when
/// not embedded.
inline std::vector<std::uint8_t> moon_near_side() {
    return sky_asset("moon_near_side");
}

}  // namespace skynet::enhanced
