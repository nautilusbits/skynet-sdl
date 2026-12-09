// Port of SkyNet.Game/Mods/HdDetail.cs: the box filter that shrinks HD and mod
// textures for DETAIL, over four kinds of texels (see hd_detail.h).

#include "assets/mods/hd_detail.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "retroeng/render/srgb.h"

namespace skynet::mods::hd_detail {

namespace {

/// A normal byte's midpoint: n = byte / 127.5 - 1.
constexpr float half = 127.5f;
constexpr float opaque_alpha = 255.0f;

/// C#'s (byte)Math.Clamp((int)(v + 0.5f), 0, 255): truncated, then clamped.
std::uint8_t to_byte(float v) {
    return static_cast<std::uint8_t>(
        std::clamp(static_cast<int>(v + 0.5f), 0, 255));
}

/// Linear 0-1 to sRGB bytes in 4096 steps (a pow per texel is slow).
const std::array<std::uint8_t, 4096>& to_srgb_table() {
    static const std::array<std::uint8_t, 4096> table = [] {
        std::array<std::uint8_t, 4096> made{};
        for (std::size_t i = 0; i < made.size(); ++i) {
            made[i] = retroeng::render::srgb::from_linear(
                static_cast<float>(i) / 4095.0f);
        }
        return made;
    }();
    return table;
}

std::uint8_t to_srgb(float linear) {
    const int index = static_cast<int>(linear * 4095.0f + 0.5f);
    return to_srgb_table()[static_cast<std::size_t>(
        std::clamp(index, 0, 4095))];
}

/// A colour texel's linear light stored as sRGB with `alpha`.
void store(std::uint8_t* into, float r, float g, float b, float alpha) {
    into[0] = to_srgb(r);
    into[1] = to_srgb(g);
    into[2] = to_srgb(b);
    into[3] = to_byte(alpha);
}

/// One target texel: the source box [x0, x1) x [y0, y1) averaged as its kind
/// says.
void box(const std::uint8_t* rgba, int w, int x0, int x1, int y0, int y1,
         Texels kind, std::uint8_t* into) {
    const float* lin = retroeng::render::srgb::to_linear_table();

    float sum_r = 0.0f;
    float sum_g = 0.0f;
    float sum_b = 0.0f;
    float sum_a = 0.0f;
    float weighted_r = 0.0f;
    float weighted_g = 0.0f;
    float weighted_b = 0.0f;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const std::size_t i =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                 static_cast<std::size_t>(x)) *
                4;
            const auto r = rgba[i];
            const auto g = rgba[i + 1];
            const auto b = rgba[i + 2];
            const auto a = rgba[i + 3];
            if (kind == Texels::Colour || kind == Texels::Opaque) {
                const float lr = lin[r];
                const float lg = lin[g];
                const float lb = lin[b];
                const float alpha = static_cast<float>(a);
                sum_r += lr;
                sum_g += lg;
                sum_b += lb;
                sum_a += alpha;
                weighted_r += lr * alpha;
                weighted_g += lg * alpha;
                weighted_b += lb * alpha;
                continue;
            }

            if (kind == Texels::Normal) {
                sum_r += static_cast<float>(r) / half - 1.0f;
                sum_g += static_cast<float>(g) / half - 1.0f;
                sum_b += static_cast<float>(b) / half - 1.0f;
            } else {
                sum_r += static_cast<float>(r);
                sum_g += static_cast<float>(g);
                sum_b += static_cast<float>(b);
            }
            sum_a += static_cast<float>(a);
        }
    }

    const float n = static_cast<float>((x1 - x0) * (y1 - y0));
    switch (kind) {
        case Texels::Colour: {
            // Clear texels add no colour (no dark fringe); all clear: the plain
            // mean.
            const float r = sum_a > 0.0f ? weighted_r / sum_a : sum_r / n;
            const float g = sum_a > 0.0f ? weighted_g / sum_a : sum_g / n;
            const float b = sum_a > 0.0f ? weighted_b / sum_a : sum_b / n;
            store(into, r, g, b, sum_a / n);
            break;
        }
        case Texels::Opaque:
            store(into, sum_r / n, sum_g / n, sum_b / n, opaque_alpha);
            break;
        case Texels::Normal: {
            const float length_squared =
                sum_r * sum_r + sum_g * sum_g + sum_b * sum_b;
            float nr = 0.0f;
            float ng = 0.0f;
            float nb = 1.0f;
            if (length_squared > 1e-12f) {
                const float length = std::sqrt(length_squared);
                nr = sum_r / length;
                ng = sum_g / length;
                nb = sum_b / length;
            }
            into[0] = to_byte((nr + 1.0f) * half);
            into[1] = to_byte((ng + 1.0f) * half);
            into[2] = to_byte((nb + 1.0f) * half);
            into[3] = to_byte(sum_a / n);
            break;
        }
        default:
            into[0] = to_byte(sum_r / n);
            into[1] = to_byte(sum_g / n);
            into[2] = to_byte(sum_b / n);
            into[3] = to_byte(sum_a / n);
            break;
    }
}

}  // namespace

int divisor(Detail detail) {
    switch (detail) {
        case Detail::Low:
            return 4;
        case Detail::Medium:
            return 2;
        default:
            return 1;
    }
}

int factor(int scale, Detail detail) {
    int f = divisor(detail);
    while (f > 1 && (scale < f || scale % f != 0)) {
        f /= 2;
    }

    return f;
}

DetailImage shrink(DetailImage image, int shrink_by, Texels kind) {
    if (shrink_by <= 1) {
        return image;
    }

    const int w = std::max(1, image.width / shrink_by);
    const int h = std::max(1, image.height / shrink_by);
    if (w == image.width && h == image.height) {
        return image;
    }

    DetailImage target;
    target.width = w;
    target.height = h;
    target.rgba = shrink_rgba(image.rgba.data(), image.width, image.height, w,
                               h, kind);
    return target;
}

std::vector<std::uint8_t> shrink_rgba(const std::uint8_t* rgba, int w, int h,
                                      int nw, int nh, Texels kind) {
    std::vector<std::uint8_t> target(static_cast<std::size_t>(nw) *
                                     static_cast<std::size_t>(nh) * 4);
    // 64-bit products: (y + 1) * h overflows int on a tall mod image.
    const auto edge = [](int i, int side, int target) {
        return static_cast<int>(static_cast<long long>(i) * side / target);
    };
    for (int y = 0; y < nh; ++y) {
        const int y0 = edge(y, h, nh);
        const int y1 = std::max(y0 + 1, edge(y + 1, h, nh));
        for (int x = 0; x < nw; ++x) {
            const int x0 = edge(x, w, nw);
            const int x1 = std::max(x0 + 1, edge(x + 1, w, nw));
            box(rgba, w, x0, x1, y0, y1, kind,
                target.data() +
                    (static_cast<std::size_t>(y) *
                         static_cast<std::size_t>(nw) +
                     static_cast<std::size_t>(x)) *
                        4);
        }
    }

    return target;
}

}  // namespace skynet::mods::hd_detail
