#pragma once

// Port of SkyNet.Edit/TerrainPng.cs: greyscale PNGs for heightmaps, without
// SDL (whose decoder keeps 8 bits). Writes grey 8 or 16-bit; reads
// non-interlaced grey, grey + alpha, RGB, RGBA (8 or 16-bit, the red or grey
// sample) and 8-bit palette images (PNG specification, ISO/IEC 15948).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace skynet::editor {

/// Bits per sample of a greyscale heightmap PNG.
enum class PngDepth {
    Bits8 = 8,
    Bits16 = 16,
};

/// A decoded PNG as one grey sample per pixel, 0..65535 (8-bit samples x 257),
/// rows top-down.
struct GreyImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint16_t> samples;
    PngDepth depth = PngDepth::Bits8;
};

/// Greyscale PNG encoding and decoding for heightmaps.
class TerrainPng {
public:
    /// A grey PNG of `samples` (0..65535, reduced to 8 bits for
    /// PngDepth::Bits8); at least `width` x `height` samples. Throws
    /// std::invalid_argument otherwise.
    static std::vector<std::uint8_t> encode(int width, int height,
                                            const std::uint16_t* samples,
                                            std::size_t count,
                                            PngDepth depth);

    static std::vector<std::uint8_t> encode(
        int width, int height, const std::vector<std::uint16_t>& samples,
        PngDepth depth);

    /// Reads a PNG's grey (or red) samples; throws std::runtime_error for what
    /// it does not read.
    static GreyImage decode(const std::uint8_t* png, std::size_t size);

    static GreyImage decode(const std::vector<std::uint8_t>& png);
};

}  // namespace skynet::editor
