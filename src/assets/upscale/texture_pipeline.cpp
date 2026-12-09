#include "assets/upscale/texture_pipeline.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace skynet::upscale {
namespace {

constexpr int neighbour_offsets[8][2] = {{-1, 0},  {1, 0},  {0, -1}, {0, 1},
                                         {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};

int mod(int a, int m) { return ((a % m) + m) % m; }

}  // namespace

void TexturePipeline::fill_holes(std::vector<float>& rgb,
                                 const std::vector<bool>& mask, int width,
                                 int height, bool wrap) {
    std::vector<bool> known = mask;
    const bool any_known =
        std::any_of(known.begin(), known.end(), [](bool k) { return k; });
    const bool any_hole =
        std::any_of(known.begin(), known.end(), [](bool k) { return !k; });
    if (!any_known || !any_hole) {
        return;
    }

    const std::size_t n =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<float> total(n * 3);
    std::vector<float> count(n);
    std::vector<bool> grow(n);
    for (int pass = 0; pass < std::max(width, height); ++pass) {
        if (std::all_of(known.begin(), known.end(), [](bool k) { return k; })) {
            break;
        }

        std::fill(total.begin(), total.end(), 0.0f);
        std::fill(count.begin(), count.end(), 0.0f);
        for (const auto& offset : neighbour_offsets) {
            const int dy = offset[0];
            const int dx = offset[1];
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    // The texel (dy, dx) away, as numpy's roll / a zero-padded
                    // shift reads it.
                    int sy = y - dy;
                    int sx = x - dx;
                    if (wrap) {
                        sy = mod(sy, height);
                        sx = mod(sx, width);
                    } else if (sy < 0 || sy >= height || sx < 0 || sx >= width) {
                        continue;
                    }

                    const std::size_t s =
                        static_cast<std::size_t>(sy) * static_cast<std::size_t>(width) +
                        static_cast<std::size_t>(sx);
                    const std::size_t d =
                        static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                        static_cast<std::size_t>(x);
                    const float k = known[s] ? 1.0f : 0.0f;
                    count[d] += k;
                    total[d * 3] += rgb[s * 3] * k;
                    total[d * 3 + 1] += rgb[s * 3 + 1] * k;
                    total[d * 3 + 2] += rgb[s * 3 + 2] * k;
                }
            }
        }

        for (std::size_t i = 0; i < n; ++i) {
            grow[i] = !known[i] && count[i] > 0.0f;
            if (grow[i]) {
                rgb[i * 3] = total[i * 3] / count[i];
                rgb[i * 3 + 1] = total[i * 3 + 1] / count[i];
                rgb[i * 3 + 2] = total[i * 3 + 2] / count[i];
            }
        }

        for (std::size_t i = 0; i < n; ++i) {
            known[i] = known[i] || grow[i];
        }
    }
}

RgbImage TexturePipeline::padded(const std::vector<float>& rgb, int width,
                                 int height, bool wrap, int pad_texels) {
    const int pw = width + 2 * pad_texels;
    const int ph = height + 2 * pad_texels;
    RgbImage output;
    output.width = pw;
    output.height = ph;
    output.rgb.resize(static_cast<std::size_t>(pw) *
                      static_cast<std::size_t>(ph) * 3);
    for (int y = 0; y < ph; ++y) {
        const int sy = wrap ? mod(y - pad_texels, height)
                            : std::clamp(y - pad_texels, 0, height - 1);
        for (int x = 0; x < pw; ++x) {
            const int sx = wrap ? mod(x - pad_texels, width)
                                : std::clamp(x - pad_texels, 0, width - 1);
            for (int c = 0; c < 3; ++c) {
                const std::size_t at =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(pw) +
                     static_cast<std::size_t>(x)) *
                        3 +
                    static_cast<std::size_t>(c);
                const std::size_t source =
                    (static_cast<std::size_t>(sy) * static_cast<std::size_t>(width) +
                     static_cast<std::size_t>(sx)) *
                        3 +
                    static_cast<std::size_t>(c);
                output.rgb[at] = static_cast<std::uint8_t>(
                    std::clamp(rgb[source] + 0.5f, 0.0f, 255.0f));
            }
        }
    }
    return output;
}

void TexturePipeline::finish(const RgbImage& scaled, int factor,
                             const std::vector<bool>& mask, int width,
                             int height,
                             const std::array<std::uint8_t, 3>& hole,
                             formats::MutableByteSpan rgba, int pad_texels) {
    const int ow = width * factor;
    const int oh = height * factor;
    const int crop = pad_texels * factor;
    if (scaled.width != ow + 2 * crop || scaled.height != oh + 2 * crop) {
        throw std::invalid_argument(
            "upscaled frame is " + std::to_string(scaled.width) + "x" +
            std::to_string(scaled.height) + ", expected " +
            std::to_string(ow + 2 * crop) + "x" + std::to_string(oh + 2 * crop));
    }

    // C# spans throw on a short buffer; raw indexing here would overrun.
    const std::size_t out_bytes = static_cast<std::size_t>(ow) *
                                  static_cast<std::size_t>(oh) * 4;
    const std::size_t scaled_bytes =
        static_cast<std::size_t>(scaled.width) *
        static_cast<std::size_t>(scaled.height) * 3;
    if (rgba.size < out_bytes || scaled.rgb.size() < scaled_bytes) {
        throw std::invalid_argument("upscaled frame buffers are too small");
    }

    for (int y = 0; y < oh; ++y) {
        for (int x = 0; x < ow; ++x) {
            const std::size_t o =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) +
                 static_cast<std::size_t>(x)) *
                4;
            const std::size_t mask_at =
                static_cast<std::size_t>(y / factor) *
                    static_cast<std::size_t>(width) +
                static_cast<std::size_t>(x / factor);
            if (mask_at < mask.size() && mask[mask_at]) {
                const std::size_t s =
                    (static_cast<std::size_t>(y + crop) *
                         static_cast<std::size_t>(scaled.width) +
                     static_cast<std::size_t>(x + crop)) *
                    3;
                rgba[o] = scaled.rgb[s];
                rgba[o + 1] = scaled.rgb[s + 1];
                rgba[o + 2] = scaled.rgb[s + 2];
                rgba[o + 3] = 255;
            } else {
                rgba[o] = hole[0];
                rgba[o + 1] = hole[1];
                rgba[o + 2] = hole[2];
                rgba[o + 3] = 0;
            }
        }
    }
}

}  // namespace skynet::upscale
