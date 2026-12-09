#pragma once

// Port of SkyNet.Upscale/TexturePipeline.cs: what a cut-out texture goes
// through on its way through an upscaler (retroeng::platform::ImageUpscaler;
// docs/hires-textures.md, tools/upscale/upscale.py), game-agnostic:
//
//   RGB + opaque mask -> holes filled from their neighbours (growing inwards)
//                     -> padded (wrapped for a repeating surface, edge-copied
//                        for a sprite)
//                     -> the upscaler -> padding cropped -> alpha = the mask by
//                        nearest, hole RGB = a given colour
//
// so no upscaler sees black around a cut-out and a tiling texture keeps its
// seams invisible.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "retroeng/platform/esrgan_tool.h"
#include "formats/bytes.h"

namespace skynet::upscale {

using retroeng::platform::RgbImage;

class TexturePipeline {
public:
    /// Source texels of padding around each frame.
    static constexpr int pad = 8;

    /// Hole texels (mask false) take the mean of their opaque neighbours,
    /// growing inwards a ring at a time (`wrap`: neighbours across the edges).
    /// In place on `rgb` (3 floats a texel).
    static void fill_holes(std::vector<float>& rgb,
                           const std::vector<bool>& mask, int width, int height,
                           bool wrap);

    /// The frame rounded to bytes and padded by `pad_texels` texels on every
    /// side: wrapped (`wrap`) or with the edge texels repeated.
    static RgbImage padded(const std::vector<float>& rgb, int width, int height,
                           bool wrap, int pad_texels = pad);

    /// An upscaled padded frame cropped back to the frame's box and written as
    /// straight RGBA into `rgba` (width*factor x height*factor): alpha is
    /// `mask` by nearest, a hole's RGB is `hole`. Throws std::invalid_argument
    /// when `scaled` is not the padded size.
    static void finish(const RgbImage& scaled, int factor,
                       const std::vector<bool>& mask, int width, int height,
                       const std::array<std::uint8_t, 3>& hole,
                       formats::MutableByteSpan rgba, int pad_texels = pad);
};

}  // namespace skynet::upscale
