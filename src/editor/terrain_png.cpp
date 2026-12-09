#include "editor/terrain_png.h"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/png_reader.h"
#include "retroeng/core/png_writer.h"

namespace skynet::editor {

namespace {

constexpr int scale8_to_16 = 257;
constexpr int bits16 = 16;

}  // namespace

std::vector<std::uint8_t> TerrainPng::encode(
    int width, int height, const std::uint16_t* samples, std::size_t count,
    PngDepth depth) {
    if (width <= 0 || height <= 0 ||
        count < static_cast<std::size_t>(width) *
                    static_cast<std::size_t>(height)) {
        throw std::invalid_argument(
            std::to_string(width) + " x " + std::to_string(height) + ": " +
            std::to_string(count) + " samples");
    }

    const int bytes_per = depth == PngDepth::Bits16 ? 2 : 1;
    const int stride = width * bytes_per;
    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(stride) * static_cast<std::size_t>(height));
    const std::size_t pixels_count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (std::size_t i = 0; i < pixels_count; ++i) {
        if (depth == PngDepth::Bits16) {
            pixels[i * 2] = static_cast<std::uint8_t>(samples[i] >> 8);
            pixels[i * 2 + 1] = static_cast<std::uint8_t>(samples[i]);
        } else {
            pixels[i] = static_cast<std::uint8_t>(
                (samples[i] + scale8_to_16 / 2) / scale8_to_16);
        }
    }

    // The engine's writer: 16-bit samples big-endian, as above.
    std::string error;
    std::vector<std::uint8_t> png = retroeng::encode_png(
        width, height,
        depth == PngDepth::Bits16 ? retroeng::PngChannels::Grey16
                                  : retroeng::PngChannels::Grey,
        pixels.data(), pixels.size(), retroeng::DeflateLevel::Optimal,
        std::nullopt, &error);
    if (png.empty()) {
        throw std::invalid_argument(error);
    }
    return png;
}

std::vector<std::uint8_t> TerrainPng::encode(
    int width, int height, const std::vector<std::uint16_t>& samples,
    PngDepth depth) {
    return encode(width, height, samples.data(), samples.size(), depth);
}

GreyImage TerrainPng::decode(const std::uint8_t* png, std::size_t size) {
    // The engine's reader; the first sample of each pixel (grey, or red of
    // RGB, RGBA and palette) is the height.
    if (png == nullptr) {
        throw std::runtime_error("not a PNG");
    }

    std::string error;
    const std::optional<retroeng::PngImage> image =
        retroeng::decode_png_samples(png, size, &error);
    if (!image) {
        throw std::runtime_error(error);
    }

    const bool wide = image->bit_depth == bits16;
    const std::size_t channels = static_cast<std::size_t>(image->channels);
    std::vector<std::uint16_t> samples(
        static_cast<std::size_t>(image->width) *
        static_cast<std::size_t>(image->height));
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const std::uint16_t sample = image->samples[i * channels];
        samples[i] = wide ? sample
                          : static_cast<std::uint16_t>(sample * scale8_to_16);
    }

    return GreyImage{image->width, image->height, std::move(samples),
                     wide ? PngDepth::Bits16 : PngDepth::Bits8};
}

GreyImage TerrainPng::decode(const std::vector<std::uint8_t>& png) {
    return decode(png.data(), png.size());
}

}  // namespace skynet::editor
