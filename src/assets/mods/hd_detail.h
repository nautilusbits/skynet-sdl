#pragma once

// Port of SkyNet.Game/Mods/HdDetail.cs: DETAIL's texture quality for HD and mod
// textures (DOS textures stay as they are): HIGH full size, MED half each side
// (a quarter of the memory), LOW a quarter (a sixteenth). Shrunk on the CPU with
// a box filter as the images are decoded, so the GPU gets the smaller texture.

#include <cstdint>
#include <vector>

#include "core/options.h"

namespace skynet::mods::hd_detail {

/// What a texture's texels hold, which says how a box of them is averaged.
enum class Texels {
    /// sRGB colour, straight alpha: averaged in linear light, weighted by
    /// alpha.
    Colour,
    /// sRGB colour whose alpha is ignored (drawn opaque): averaged in linear
    /// light, alpha 255.
    Opaque,
    /// Plain values (occlusion, roughness, metal): the bytes averaged.
    Data,
    /// A tangent-space normal (127.5 + 127.5 n): averaged, made unit again;
    /// alpha as data.
    Normal,
};

/// An RGBA8 image, rows top-down.
struct DetailImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

/// Each side divided by: HIGH 1, MED 2, LOW 4.
int divisor(Detail detail);

/// The divisor for a record's HD texture `scale` times the record's size: the
/// largest power of two up to divisor(detail) that divides the scale, so the
/// shrunk texture is still a whole multiple of the record (x4 at LOW: 4; x6 at
/// LOW: 2; x3: 1).
int factor(int scale, Detail detail);

/// An image with each side divided by `divisor` (at least 1 texel); divisor 1:
/// the image itself.
DetailImage shrink(DetailImage image, int divisor, Texels kind);

/// RGBA8 `w` x `h` boxed down to `nw` x `nh`: each target texel the mean of the
/// source texels it covers (an uneven side spreads them: 3 to 1 takes all
/// three).
std::vector<std::uint8_t> shrink_rgba(const std::uint8_t* rgba, int w, int h,
                                      int nw, int nh, Texels kind);

}  // namespace skynet::mods::hd_detail
