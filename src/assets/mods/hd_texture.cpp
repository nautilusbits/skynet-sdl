#include "assets/mods/hd_texture.h"

namespace skynet::mods {

void premultiply(formats::MutableByteSpan rgba, bool opaque) {
    for (std::size_t i = 0; i + 3 < rgba.size; i += 4) {
        if (opaque) {
            rgba[i + 3] = 255;
            continue;
        }

        const unsigned a = rgba[i + 3];
        rgba[i] = static_cast<std::uint8_t>((rgba[i] * a + 127) / 255);
        rgba[i + 1] = static_cast<std::uint8_t>((rgba[i + 1] * a + 127) / 255);
        rgba[i + 2] = static_cast<std::uint8_t>((rgba[i + 2] * a + 127) / 255);
    }
}

}  // namespace skynet::mods
