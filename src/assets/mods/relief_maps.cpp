#include "assets/mods/relief_maps.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace skynet::mods {

namespace {

int index_of(int i, int size, bool wrap) {
    if (wrap) {
        return ((i % size) + size) % size;
    }
    return std::clamp(i, 0, size - 1);
}

/// A separable Gaussian blur (radius 3 sigma), wrapped or edge-clamped.
std::vector<float> blur(const std::vector<float>& source, int w, int h,
                        float sigma, bool wrap) {
    const int radius = static_cast<int>(std::ceil(3.0f * sigma));
    std::vector<float> weights(static_cast<std::size_t>(2 * radius + 1));
    float total = 0.0f;
    for (int i = -radius; i <= radius; ++i) {
        weights[static_cast<std::size_t>(i + radius)] =
            std::exp(-static_cast<float>(i) * static_cast<float>(i) /
                     (2.0f * sigma * sigma));
        total += weights[static_cast<std::size_t>(i + radius)];
    }
    for (float& weight : weights) {
        weight /= total;
    }

    std::vector<float> across(static_cast<std::size_t>(w) * h);
    std::vector<float> result(static_cast<std::size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int i = -radius; i <= radius; ++i) {
                sum += weights[static_cast<std::size_t>(i + radius)] *
                       source[static_cast<std::size_t>(y) * w +
                              index_of(x + i, w, wrap)];
            }
            across[static_cast<std::size_t>(y) * w + x] = sum;
        }
    }

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int i = -radius; i <= radius; ++i) {
                sum += weights[static_cast<std::size_t>(i + radius)] *
                       across[static_cast<std::size_t>(
                                  index_of(y + i, h, wrap)) *
                                  w +
                              x];
            }
            result[static_cast<std::size_t>(y) * w + x] = sum;
        }
    }
    return result;
}

std::uint8_t unit(float v) {
    return static_cast<std::uint8_t>(
        std::clamp(std::round(128.0f + 127.0f * v), 1.0f, 255.0f));
}

float smooth(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

void frame(formats::ByteSpan rgba, int w, int h, int scale, bool wrap,
           formats::MutableByteSpan normal,
           formats::MutableByteSpan roughness) {
    const int n = w * h;
    std::vector<float> lum(static_cast<std::size_t>(n));
    std::vector<float> square(static_cast<std::size_t>(n));
    std::vector<float> sat(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const float r = rgba[static_cast<std::size_t>(i) * 4] / 255.0f;
        const float g = rgba[static_cast<std::size_t>(i) * 4 + 1] / 255.0f;
        const float b = rgba[static_cast<std::size_t>(i) * 4 + 2] / 255.0f;
        lum[static_cast<std::size_t>(i)] =
            0.2126f * r + 0.7152f * g + 0.0722f * b;
        square[static_cast<std::size_t>(i)] =
            lum[static_cast<std::size_t>(i)] *
            lum[static_cast<std::size_t>(i)];
        const float max = std::max(r, std::max(g, b));
        const float min = std::min(r, std::min(g, b));
        sat[static_cast<std::size_t>(i)] =
            max > 0.0f ? (max - min) / max : 0.0f;
    }

    const std::vector<float> heights =
        blur(lum, w, h, ReliefMaps::height_blur * static_cast<float>(scale),
             wrap);
    const float k = ReliefMaps::depth * static_cast<float>(scale) / 8.0f;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto at = [&](int dx, int dy) {
                return heights[static_cast<std::size_t>(
                                   index_of(y + dy, h, wrap)) *
                                   w +
                               index_of(x + dx, w, wrap)];
            };
            const float gx = at(1, -1) + 2.0f * at(1, 0) + at(1, 1) -
                             at(-1, -1) - 2.0f * at(-1, 0) - at(-1, 1);
            const float gy = at(-1, 1) + 2.0f * at(0, 1) + at(1, 1) -
                             at(-1, -1) - 2.0f * at(0, -1) - at(1, -1);
            const float nx = -gx * k;
            const float ny = -gy * k;
            const float inv = 1.0f / std::sqrt(nx * nx + ny * ny + 1.0f);
            const std::size_t o =
                (static_cast<std::size_t>(y) * w + x) * 3;
            normal[o] = unit(nx * inv);
            normal[o + 1] = unit(ny * inv);
            normal[o + 2] = unit(inv);
        }
    }

    const float sigma =
        ReliefMaps::contrast_blur * static_cast<float>(scale);
    const std::vector<float> mean = blur(lum, w, h, sigma, wrap);
    const std::vector<float> mean_square = blur(square, w, h, sigma, wrap);
    const std::vector<float> mean_sat = blur(sat, w, h, sigma, wrap);
    for (int i = 0; i < n; ++i) {
        const std::size_t at = static_cast<std::size_t>(i);
        const float contrast = std::sqrt(
            std::max(mean_square[at] - mean[at] * mean[at], 0.0f));
        const float metal =
            (1.0f - smooth(0.12f, 0.35f, mean_sat[at])) *
            smooth(0.2f, 0.55f, mean[at]) *
            (1.0f - smooth(0.04f, 0.12f, contrast));
        const float rough =
            std::clamp(ReliefMaps::base_roughness +
                           ReliefMaps::contrast_roughness * contrast -
                           ReliefMaps::metal_smoothing * metal,
                       ReliefMaps::min_roughness, 1.0f);
        roughness[at] =
            static_cast<std::uint8_t>(std::round(rough * 255.0f));
    }
}

}  // namespace

std::pair<std::vector<std::uint8_t>, std::vector<std::uint8_t>> ReliefMaps::make(
    formats::ByteSpan rgba, int width, int height, int frames,
    int scale, bool wrap) {
    if (frames < 1 || height % frames != 0 ||
        rgba.size <
            static_cast<std::size_t>(width) * height * 4) {
        throw std::invalid_argument(
            std::to_string(width) + "x" + std::to_string(height) + " in " +
            std::to_string(frames) + " frames: " +
            std::to_string(rgba.size) + " bytes");
    }

    std::vector<std::uint8_t> normal(
        static_cast<std::size_t>(width) * height * 3);
    std::vector<std::uint8_t> roughness(
        static_cast<std::size_t>(width) * height);
    const int frame_height = height / frames;
    const int n = width * frame_height;
    for (int f = 0; f < frames; ++f) {
        const std::size_t at = static_cast<std::size_t>(f) * n;
        frame(rgba.slice(at * 4, static_cast<std::size_t>(n) * 4), width,
              frame_height, std::max(scale, 1), wrap,
              formats::MutableByteSpan(normal).subspan(
                  at * 3, static_cast<std::size_t>(n) * 3),
              formats::MutableByteSpan(roughness).subspan(
                  at, static_cast<std::size_t>(n)));
    }
    return {std::move(normal), std::move(roughness)};
}

}  // namespace skynet::mods
