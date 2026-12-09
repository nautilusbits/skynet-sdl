#pragma once

// An HD texture as the enhanced look takes it: premultiplied RGBA8 (or
// opaque), rows top-down, an animated record's frames stacked downwards.

#include <cstdint>
#include <optional>
#include <vector>

#include "formats/bytes.h"

namespace skynet::mods {

struct HdTexture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;

    /// The relief layer (RRR_n.png and RRR_r.png, docs/hires-textures.md) at
    /// the same size, as Renderer::replace_texture() takes it: the
    /// tangent-space normal in rgb (stored as 128 + 127 n, so that the sRGB
    /// decode gives that byte / 255 back), the roughness in alpha; empty: none.
    std::vector<std::uint8_t> relief{};
};

/// Straight RGBA made premultiplied in place, or opaque (alpha 255).
void premultiply(formats::MutableByteSpan rgba, bool opaque);

}  // namespace skynet::mods
