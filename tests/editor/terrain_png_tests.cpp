// Heightmap PNGs (TerrainPng): grey 8/16-bit round trips, and the first
// sample of grey + alpha, RGB, RGBA and palette files as 0..65535 grey
// (8-bit x 257); interlaced and damaged files throw std::runtime_error.

#include "support/test_support.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "retroeng/core/crc32.h"
#include "retroeng/core/deflate.h"
#include "editor/terrain_png.h"

namespace skynet_tests {
namespace {

using Bytes = std::vector<std::uint8_t>;
using skynet::editor::GreyImage;
using skynet::editor::PngDepth;
using skynet::editor::TerrainPng;

constexpr int colour_grey = 0;
constexpr int colour_rgb = 2;
constexpr int colour_palette = 3;
constexpr int colour_grey_alpha = 4;
constexpr int colour_rgba = 6;
constexpr std::uint32_t adler_mod = 65521;

void put_u32(Bytes& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24));
    out.push_back(static_cast<std::uint8_t>(value >> 16));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

/// One chunk: length | type | body | CRC-32 (type + body).
void put_chunk(Bytes& out, const char* type, const Bytes& body) {
    put_u32(out, static_cast<std::uint32_t>(body.size()));
    Bytes typed(type, type + 4);
    typed.insert(typed.end(), body.begin(), body.end());
    out.insert(out.end(), typed.begin(), typed.end());
    put_u32(out, retroeng::crc32(typed.data(), typed.size()));
}

/// zlib: header, raw Deflate, Adler-32 (RFC 1950).
Bytes zlib(const Bytes& data) {
    Bytes out{0x78, 0x9C};
    const Bytes body = retroeng::deflate_raw(data.data(), data.size());
    out.insert(out.end(), body.begin(), body.end());

    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t byte : data) {
        a = (a + byte) % adler_mod;
        b = (b + a) % adler_mod;
    }
    put_u32(out, b << 16 | a);
    return out;
}

/// A PNG of `pixels` (stored bytes, rows top-down, filter 0).
Bytes make_png(int width, int height, int colour, int depth,
               const Bytes& pixels, const Bytes& palette = {},
               int interlace = 0) {
    Bytes out{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    Bytes header;
    put_u32(header, static_cast<std::uint32_t>(width));
    put_u32(header, static_cast<std::uint32_t>(height));
    header.push_back(static_cast<std::uint8_t>(depth));
    header.push_back(static_cast<std::uint8_t>(colour));
    header.push_back(0);
    header.push_back(0);
    header.push_back(static_cast<std::uint8_t>(interlace));
    put_chunk(out, "IHDR", header);

    if (!palette.empty()) {
        put_chunk(out, "PLTE", palette);
    }

    // Filter byte 0 (none) before each row.
    const std::size_t stride = pixels.size() / static_cast<std::size_t>(height);
    Bytes raw;
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        const auto row = pixels.begin() + static_cast<std::ptrdiff_t>(stride * static_cast<std::size_t>(y));
        raw.insert(raw.end(), row, row + static_cast<std::ptrdiff_t>(stride));
    }
    put_chunk(out, "IDAT", zlib(raw));
    put_chunk(out, "IEND", {});
    return out;
}

bool throws_runtime(const Bytes& png) {
    try {
        (void)TerrainPng::decode(png);
    } catch (const std::runtime_error&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

void grey_round_trips() {
    const std::vector<std::uint16_t> heights{0, 257, 0x1234, 0xFFFF, 0x8000, 514};

    const GreyImage wide = TerrainPng::decode(
        TerrainPng::encode(3, 2, heights, PngDepth::Bits16));
    CHECK_EQ(3, wide.width);
    CHECK_EQ(2, wide.height);
    CHECK(wide.depth == PngDepth::Bits16);
    CHECK(wide.samples == heights);

    // 8 bits: each sample rounded to its nearest x 257.
    const GreyImage narrow = TerrainPng::decode(
        TerrainPng::encode(3, 2, heights, PngDepth::Bits8));
    CHECK(narrow.depth == PngDepth::Bits8);
    CHECK((narrow.samples ==
           std::vector<std::uint16_t>{0, 257, 18 * 257, 0xFFFF, 128 * 257, 514}));
}

void colour_types_read_first_sample() {
    // Grey + alpha 8-bit, 2 x 1: grey 10 / alpha 0, grey 200 / alpha 255.
    const GreyImage grey_alpha = TerrainPng::decode(
        make_png(2, 1, colour_grey_alpha, 8, {10, 0, 200, 255}));
    CHECK(grey_alpha.depth == PngDepth::Bits8);
    CHECK((grey_alpha.samples == std::vector<std::uint16_t>{10 * 257, 200 * 257}));

    // RGB 16-bit, 1 x 2: red 0x1234 / 0xABCD, green and blue ignored.
    const GreyImage rgb16 = TerrainPng::decode(make_png(
        1, 2, colour_rgb, 16,
        {0x12, 0x34, 0xFF, 0xFF, 0x00, 0x00, 0xAB, 0xCD, 0x00, 0x01, 0x02, 0x03}));
    CHECK(rgb16.depth == PngDepth::Bits16);
    CHECK((rgb16.samples == std::vector<std::uint16_t>{0x1234, 0xABCD}));

    // RGBA 8-bit, 2 x 1.
    const GreyImage rgba = TerrainPng::decode(
        make_png(2, 1, colour_rgba, 8, {7, 1, 2, 3, 255, 9, 9, 0}));
    CHECK((rgba.samples == std::vector<std::uint16_t>{7 * 257, 255 * 257}));

    // Palette 8-bit, 3 x 1: indexes 2, 0, 1 -> the entries' red.
    const GreyImage palette = TerrainPng::decode(make_png(
        3, 1, colour_palette, 8, {2, 0, 1}, {40, 1, 1, 80, 2, 2, 120, 3, 3}));
    CHECK(palette.depth == PngDepth::Bits8);
    CHECK((palette.samples ==
           std::vector<std::uint16_t>{120 * 257, 40 * 257, 80 * 257}));
}

void refused_files_throw() {
    CHECK(throws_runtime({}));
    CHECK(throws_runtime({'n', 'o', 't', ' ', 'p', 'n', 'g', '!', 0, 0}));

    // Interlaced (Adam7): refused, not misread.
    CHECK(throws_runtime(make_png(1, 1, colour_rgb, 8, {1, 2, 3}, {}, 1)));

    // Cut short inside the image data.
    Bytes cut = TerrainPng::encode(2, 2, std::vector<std::uint16_t>(4, 999),
                                   PngDepth::Bits16);
    cut.resize(cut.size() - 20);
    CHECK(throws_runtime(cut));

    // 4-bit grey: not read.
    CHECK(throws_runtime(make_png(2, 1, colour_grey, 4, {0x12})));
}

}  // namespace

TEST_SUITE("terrain_png") {

TEST_CASE("terrain_png: grey round trips") {
    grey_round_trips();
}

TEST_CASE("terrain_png: colour types read first sample") {
    colour_types_read_first_sample();
}

TEST_CASE("terrain_png: refused files throw") {
    refused_files_throw();
}

}  // TEST_SUITE

}  // namespace skynet_tests
