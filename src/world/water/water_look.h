#pragma once

// Port of SkyNet.Game/Water/WaterLook.cs: how water looks in SKYNET.EXE v1.01.
// There is no surface polygon: after the 3D frame FUN_00121148 runs FUN_0015859c
// (unless [0x38904] = 2, the torpedo ride), which walks the span buffer row by
// row below the water plane's horizon and, for every span farther than the plane
// at that row, remaps the pixels through one HAZE row (FUN_00120f85 copies
// HAZE.005 row 8 for marker 103, HAZE.006 row 3 for 104, to [0x38914]), each
// read from x - 1, x or x + 1 (a +-4 random walk per row and frame: a one-pixel
// shimmer). Under water ([0x30a50] bit 0x4000000) the palette is SKYNTWTR.COL
// instead of SKYNET.COL ([0x53700] := [0x5001d], FUN_0012ea6b).
//
// The original look draws from palette indices, so it applies the HAZE row
// itself (`remap`, through the renderer's plane remap, with the shimmer). The
// enhanced look's frame is RGB: there both remaps are fitted per channel as
// c' = a*c + b over the palette and drawn as an alpha blend: (1 - alpha)*c +
// alpha*C with alpha = 1 - a, C = b / alpha. The row is a light touch: 87 of
// the 256 indices stay, the rest step to a neighbour a little bluer or lighter
// (darks and greys +8..+20 blue, the saturated ramps one step darker).

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::formats {
class GameData;
class Palette;
}  // namespace skynet::formats

namespace skynet::water {

class WaterLevel;

/// An 8-bit RGB colour (the C# tuple the palette indexer returns).
struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

struct WaterLook {
    /// HAZE.005 row 8 through SKYNET.COL, fitted: ~0.9*c + (10, 12, 19).
    static constexpr retroeng::Vec4 default_surface{100.0f / 255.0f,
                                                    120.0f / 255.0f,
                                                    190.0f / 255.0f, 0.1f};
    /// SKYNTWTR.COL = 0.5*c + (35, 35, 126) of SKYNET.COL.
    static constexpr retroeng::Vec4 default_underwater{70.0f / 255.0f,
                                                       70.0f / 255.0f,
                                                       252.0f / 255.0f, 0.5f};
    static constexpr const char* underwater_palette = "SKYNTWTR.COL";

    /// The blend colour (rgb) and alpha for the surface and under water.
    retroeng::Vec4 surface = default_surface;
    retroeng::Vec4 underwater = default_underwater;
    /// The HAZE row (256 indices: index -> index); nullopt when the file is
    /// missing.
    std::optional<std::vector<std::uint8_t>> remap;

    /// The look of `water` from the data, each part falling back to its
    /// default.
    static WaterLook load(const formats::GameData& data,
                          const formats::Palette& palette,
                          const WaterLevel& water);

    /// The blend colour (rgb) and alpha that best turn each colour of
    /// `palette` into `target`'s: a least-squares c' = a*c + b per channel,
    /// alpha = 1 - mean a. Nullopt when the remap does not darken towards a
    /// colour (alpha outside (0, 1]).
    static std::optional<retroeng::Vec4> fit(
        const formats::Palette& palette,
        const std::function<Rgb(int)>& target);
};

}  // namespace skynet::water
