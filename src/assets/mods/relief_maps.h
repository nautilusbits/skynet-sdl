#pragma once

// Port of SkyNet.Upscale/ReliefMaps.cs: a surface's relief guessed from its
// upscaled colour (docs/hires-textures.md):
//
//   luminance --> blurred (sigma 0.6 source texel: the old art's dither stays
//                 flat) --> Sobel --> tangent-space normal
//   luminance, saturation --> local mean and contrast (sigma 1.5 source texels)
//                          --> roughness
//
// The normal: x along the image's columns (+u), y down its rows (+v), z out of
// the surface, each stored as 128 + 127 n (flat: exactly 128, 128, 255).
// Roughness: 0-255 for 0-1; a busy or contrasty texel is rough, a grey, fairly
// bright, even one (a metal panel) smoother. Each frame of a stack on its own.

#include <cstdint>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::mods {

class ReliefMaps {
public:
    /// The height's blur (sigma, source texels).
    static constexpr float height_blur = 0.6f;
    /// How deep luminance 0..1 is, in source texels.
    static constexpr float depth = 6.0f;
    /// The roughness's window (sigma, source texels).
    static constexpr float contrast_blur = 1.5f;
    static constexpr float base_roughness = 0.85f;
    static constexpr float contrast_roughness = 1.5f;
    static constexpr float metal_smoothing = 0.45f;
    static constexpr float min_roughness = 0.3f;

    /// The maps of straight RGBA8 `width` x `height` (`frames` stacked
    /// downwards), upscaled `scale` times from the art; `wrap`: it tiles
    /// (neighbours across the edges). Returns RGB (the normal) and one byte a
    /// texel (the roughness). Throws std::invalid_argument when the sizes do
    /// not match.
    static std::pair<std::vector<std::uint8_t>, std::vector<std::uint8_t>> make(
        formats::ByteSpan rgba, int width, int height, int frames,
        int scale, bool wrap);
};

}  // namespace skynet::mods
