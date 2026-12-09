// The hi-res texture pipeline's tests: the emission classifier, the frame
// pipeline (holes, padding, cropping), the PNG writer against the engine's
// decoder, the relief maps, and MaterialGuess's measurements and guesses.

#include "support/test_support.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/platform/png_image.h"
#include "formats/bytes.h"
#include "formats/palette.h"
#include "assets/emission_classifier.h"
#include "app/hires_job.h"
#include "assets/mods/hires_textures.h"
#include "assets/mods/material_guess.h"
#include "assets/mods/material_table.h"
#include "assets/upscale/texture_pipeline.h"

namespace skynet_tests {
namespace {

using skynet::formats::ByteSpan;
using skynet::formats::MutableByteSpan;
using skynet::formats::Palette;
using skynet::EmissionClassifier;
using skynet::EmissionResult;
using skynet::app::HiresJob;
using skynet::mods::HiresTextures;
using skynet::mods::UpscaleFailed;
using skynet::mods::MaterialGuess;
using skynet::mods::SurfacePreset;
using skynet::upscale::RgbImage;
using skynet::upscale::TexturePipeline;
using retroeng::platform::ToolError;

/// A palette of the indices the tests use: 0 black, 1 white, 2 grey, 3 red,
/// 4 blue, 5 orange; every other index black.
Palette test_palette() {
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(Palette::raw_size),
                                  0);
    const auto set = [&rgb](int index, std::uint8_t r, std::uint8_t g,
                            std::uint8_t b) {
        rgb[static_cast<std::size_t>(index) * 3] = r;
        rgb[static_cast<std::size_t>(index) * 3 + 1] = g;
        rgb[static_cast<std::size_t>(index) * 3 + 2] = b;
    };
    set(0, 0, 0, 0);
    set(1, 255, 255, 255);
    set(2, 128, 128, 128);
    set(3, 255, 0, 0);
    set(4, 0, 0, 255);
    set(5, 255, 128, 0);
    const std::optional<Palette> parsed =
        Palette::parse(ByteSpan(rgb.data(), rgb.size()));
    CHECK(parsed.has_value());
    if (parsed) {
        return *parsed;
    }
    // Unreachable: 768 bytes always parse. A black palette keeps the caller
    // honest if the parser ever changes.
    std::vector<std::uint8_t> black(static_cast<std::size_t>(Palette::raw_size),
                                    0);
    return *Palette::parse(ByteSpan(black));
}

bool close_to(float expected, float actual, float tolerance = 1e-4f) {
    return std::fabs(expected - actual) <= tolerance;
}

// ---- the classifier ---------------------------------------------------------

void emission_lit_test() {
    CHECK(EmissionClassifier::is_lit(255, 255, 255));
    CHECK(!EmissionClassifier::is_lit(0, 0, 0));
    CHECK(!EmissionClassifier::is_lit(128, 128, 128));
    // A saturated colour is lit by its brightest channel: 255 * 85 / 100 = 216.
    CHECK(EmissionClassifier::is_lit(255, 0, 0));
    CHECK(!EmissionClassifier::is_lit(250, 0, 0));  // 212
    CHECK(EmissionClassifier::is_lit(0, 0, 252));   // 214 = cut8
    CHECK(!EmissionClassifier::is_lit(0, 0, 251));  // 213
}

void emission_classify_test() {
    const Palette palette = test_palette();
    const std::vector<std::uint8_t> pixels = {1, 2, 3, 0};  // white, grey, red, hole
    const EmissionResult result =
        EmissionClassifier::classify(ByteSpan(pixels.data(), pixels.size()),
                                     palette);
    CHECK_EQ(2, result.lit_texels);
    CHECK_EQ(3, result.counted_texels);
    CHECK(close_to(2.0f / 3.0f, result.lit_fraction));
    // 2/3 lit is over emission_max: no pale wall becomes a lamp.
    CHECK(!result.emissive);
    CHECK(close_to(1.0f, result.mean_lit_colour.x));
    CHECK(close_to(0.5f, result.mean_lit_colour.y));
    CHECK(close_to(0.5f, result.mean_lit_colour.z));

    const EmissionResult all =
        EmissionClassifier::classify(ByteSpan(pixels.data(), pixels.size()),
                                     palette, false, true);
    CHECK_EQ(4, all.counted_texels);
    CHECK_EQ(2, all.lit_texels);
    // Index 0 counts but never lights, even though colour 0 is black anyway.
    CHECK_EQ(0, all.mask.size());
}

void emission_mask_test() {
    const Palette palette = test_palette();
    std::vector<std::uint8_t> pixels(100, 2);  // grey: counted, not lit
    pixels[0] = 1;                             // one white texel: 1 % lit
    const EmissionResult result =
        EmissionClassifier::classify(ByteSpan(pixels.data(), pixels.size()),
                                     palette, true);
    CHECK(result.emissive);
    CHECK_EQ(1, result.lit_texels);
    CHECK_EQ(100, result.counted_texels);
    CHECK_EQ(100, result.mask.size());
    if (result.mask.size() == 100) {
        CHECK_EQ(1, static_cast<int>(result.mask[0]));
        CHECK_EQ(0, static_cast<int>(result.mask[1]));
    }

    // Without want_mask the mask stays empty.
    const EmissionResult plain = EmissionClassifier::classify(
        ByteSpan(pixels.data(), pixels.size()), palette);
    CHECK(plain.emissive);
    CHECK_EQ(0, plain.mask.size());
}

// ---- the frame pipeline -----------------------------------------------------

void fill_holes_test() {
    // 3 x 1: a hole between two known texels takes their mean.
    std::vector<float> rgb = {10.0f, 20.0f, 30.0f, -1.0f, -1.0f, -1.0f,
                              110.0f, 120.0f, 130.0f};
    const std::vector<bool> mask = {true, false, true};
    TexturePipeline::fill_holes(rgb, mask, 3, 1, false);
    CHECK(close_to(60.0f, rgb[3]));
    CHECK(close_to(70.0f, rgb[4]));
    CHECK(close_to(80.0f, rgb[5]));

    // The wrap reaches across the edge: the first texel's left neighbour is
    // the last one.
    std::vector<float> wrapped = {0.0f, 0.0f, 0.0f, -1.0f, -1.0f, -1.0f,
                                  20.0f, 40.0f, 60.0f};
    const std::vector<bool> wrapped_mask = {true, false, true};
    TexturePipeline::fill_holes(wrapped, wrapped_mask, 3, 1, true);
    // The hole (index 1) sees both texels either way; the same mean.
    CHECK(close_to(10.0f, wrapped[3]));
    CHECK(close_to(20.0f, wrapped[4]));
    CHECK(close_to(30.0f, wrapped[5]));
}

void padded_test() {
    const RgbImage image = TexturePipeline::padded(
        {0.0f, 1.0f, 2.0f, 10.0f, 11.0f, 12.0f, 20.0f, 21.0f, 22.0f, 30.0f,
         31.0f, 32.0f},
        2, 2, false, 1);
    CHECK_EQ(4, image.width);
    CHECK_EQ(4, image.height);
    const auto rgb_at = [&image](int x, int y, int c) {
        return static_cast<int>(
            image.rgb[(static_cast<std::size_t>(y) *
                           static_cast<std::size_t>(image.width) +
                       static_cast<std::size_t>(x)) *
                          3 +
                      static_cast<std::size_t>(c)]);
    };
    CHECK_EQ(0, rgb_at(0, 0, 0));    // the top-left corner repeats (0, 0)
    CHECK_EQ(0, rgb_at(1, 1, 0));    // the frame's own (0, 0)
    CHECK_EQ(10, rgb_at(2, 1, 0));   // (1, 0)
    CHECK_EQ(30, rgb_at(2, 2, 0));   // (1, 1)
    CHECK_EQ(30, rgb_at(3, 3, 0));   // the bottom-right corner repeats (1, 1)

    const RgbImage wrapped = TexturePipeline::padded(
        {0.0f, 1.0f, 2.0f, 10.0f, 11.0f, 12.0f, 20.0f, 21.0f, 22.0f, 30.0f,
         31.0f, 32.0f},
        2, 2, true, 1);
    const auto wrapped_at = [&wrapped](int x, int y) {
        return static_cast<int>(
            wrapped.rgb[(static_cast<std::size_t>(y) *
                             static_cast<std::size_t>(wrapped.width) +
                         static_cast<std::size_t>(x)) *
                        3]);
    };
    CHECK_EQ(30, wrapped_at(0, 0));  // (-1, -1) wraps to (1, 1)
    CHECK_EQ(20, wrapped_at(3, 0));  // (2, -1) wraps to (0, 1)
    CHECK_EQ(0, wrapped_at(1, 1));   // (0, 0)
}

void finish_test() {
    const std::vector<bool> covered = {true};
    const std::array<std::uint8_t, 3> hole = {1, 2, 3};
    // One texel at factor 2 is 2 x 2; one padding texel is 2 x 2 more a side,
    // so the scaled frame is 6 x 6.
    RgbImage scaled;
    scaled.width = 6;
    scaled.height = 6;
    scaled.rgb.assign(6 * 6 * 3, 7);
    std::vector<std::uint8_t> rgba(2 * 2 * 4, 0);
    TexturePipeline::finish(scaled, 2, covered, 1, 1, hole,
                            MutableByteSpan(rgba), /*pad_texels=*/1);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK_EQ(7, static_cast<int>(rgba[i * 4]));
        CHECK_EQ(7, static_cast<int>(rgba[i * 4 + 1]));
        CHECK_EQ(7, static_cast<int>(rgba[i * 4 + 2]));
        CHECK_EQ(255, static_cast<int>(rgba[i * 4 + 3]));
    }

    const std::vector<bool> hole_mask = {false};
    std::fill(rgba.begin(), rgba.end(), 255);
    TexturePipeline::finish(scaled, 2, hole_mask, 1, 1, hole,
                            MutableByteSpan(rgba), /*pad_texels=*/1);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK_EQ(1, static_cast<int>(rgba[i * 4]));
        CHECK_EQ(2, static_cast<int>(rgba[i * 4 + 1]));
        CHECK_EQ(3, static_cast<int>(rgba[i * 4 + 2]));
        CHECK_EQ(0, static_cast<int>(rgba[i * 4 + 3]));
    }

    RgbImage wrong = scaled;
    wrong.width = 5;
    wrong.height = 6;
    CHECK_THROWS(TexturePipeline::finish(wrong, 2, covered, 1, 1, hole,
                                         MutableByteSpan(rgba),
                                         /*pad_texels=*/1));
}

// ---- the relief maps --------------------------------------------------------

void relief_test() {
    std::random_device device;
    const std::string folder =
        "skynet_relief_test_" + std::to_string(device());
    const std::filesystem::path base =
        std::filesystem::current_path() / folder;
    std::error_code error;
    std::filesystem::create_directories(base, error);
    if (error) {
        CHECK(!"could not make the relief test's folder");
        return;
    }

    const std::string path = (base / "000.png").string();
    std::vector<std::uint8_t> rgba(4 * 4 * 4, 0);
    for (std::size_t i = 0; i < 16; ++i) {
        rgba[i * 4] = static_cast<std::uint8_t>(i * 16);
        rgba[i * 4 + 1] = static_cast<std::uint8_t>(255 - i * 8);
        rgba[i * 4 + 2] = 64;
        rgba[i * 4 + 3] = 255;
    }
    const std::int64_t bytes =
        HiresTextures::write_relief(path, 4, 4, 1, 1, ByteSpan(rgba));
    CHECK(bytes > 0);
    CHECK(retroeng::file_exists((base / "000_n.png").string()));
    CHECK(retroeng::file_exists((base / "000_r.png").string()));

    const std::vector<std::uint8_t> normal =
        read_file((base / "000_n.png").string());
    const std::optional<retroeng::platform::RgbaImage> normal_image =
        retroeng::platform::decode_png(normal);
    CHECK(normal_image.has_value());
    if (normal_image) {
        CHECK_EQ(4, normal_image->width);
        CHECK_EQ(4, normal_image->height);
    }
    const std::optional<retroeng::platform::RgbaImage> roughness =
        retroeng::platform::decode_png(
            read_file((base / "000_r.png").string()));
    CHECK(roughness.has_value());
    if (roughness) {
        CHECK_EQ(4, roughness->width);
    }

    std::filesystem::remove_all(base, error);
}

// ---- MaterialGuess ----------------------------------------------------------

void material_measure_test() {
    const Palette palette = test_palette();
    // Four white texels: bright, flat, grey.
    const std::vector<std::uint8_t> white = {1, 1, 1, 1};
    const MaterialGuess::Stats flat = MaterialGuess::measure(
        ByteSpan(white.data(), white.size()), 2, 2, palette);
    CHECK(close_to(1.0f, flat.brightness));
    CHECK(close_to(0.0f, flat.contrast));
    CHECK(close_to(0.0f, flat.busy));
    CHECK(close_to(0.0f, flat.saturation));
    CHECK(close_to(-1.0f, flat.hue));
    CHECK(close_to(0.0f, flat.blue));
    CHECK(close_to(0.0f, flat.holes));

    // A cut-out: three of the four texels are index 0.
    const std::vector<std::uint8_t> cut_out = {1, 0, 0, 0};
    const MaterialGuess::Stats holes = MaterialGuess::measure(
        ByteSpan(cut_out.data(), cut_out.size()), 2, 2, palette);
    CHECK(close_to(0.75f, holes.holes));
    CHECK(close_to(1.0f, holes.brightness));

    // Pure red: hue 0, fully saturated; pure blue: hue 240.
    const std::vector<std::uint8_t> red = {3};
    const MaterialGuess::Stats red_stats =
        MaterialGuess::measure(ByteSpan(red.data(), red.size()), 1, 1, palette);
    CHECK(close_to(0.0f, red_stats.hue, 1e-3f));
    CHECK(close_to(1.0f, red_stats.saturation));
    CHECK(close_to(0.299f, red_stats.brightness, 1e-3f));
    CHECK(close_to(-1.0f, red_stats.blue, 1e-3f));

    const std::vector<std::uint8_t> blue = {4};
    const MaterialGuess::Stats blue_stats = MaterialGuess::measure(
        ByteSpan(blue.data(), blue.size()), 1, 1, palette);
    CHECK(close_to(240.0f, blue_stats.hue, 1e-3f));

    // Busy: a bright/dark checkerboard has a step in every direction.
    const std::vector<std::uint8_t> checker = {1, 2, 2, 1};
    const MaterialGuess::Stats busy = MaterialGuess::measure(
        ByteSpan(checker.data(), checker.size()), 2, 2, palette);
    CHECK(busy.busy > 0.0f);
}

void material_guess_test() {
    const auto guess = [](MaterialGuess::Stats stats,
                          EmissionResult emission) {
        return MaterialGuess::guess(stats, emission);
    };

    // A dull, darkish record with a little whitish light: a lamp.
    MaterialGuess::Stats lamp;
    lamp.brightness = 0.2f;
    lamp.saturation = 0.1f;
    EmissionResult lamp_light;
    lamp_light.emissive = true;
    lamp_light.lit_fraction = 0.05f;
    lamp_light.mean_lit_colour = {0.6f, 0.6f, 0.55f};
    CHECK_EQ(SurfacePreset::Emissive, guess(lamp, lamp_light));

    // A green screen: emissive and saturated.
    EmissionResult screen_light = lamp_light;
    screen_light.mean_lit_colour = {0.1f, 0.9f, 0.2f};
    CHECK_EQ(SurfacePreset::Glass, guess(lamp, screen_light));

    // A cut-out is not a surface at all.
    MaterialGuess::Stats cut;
    cut.holes = 0.5f;
    CHECK_EQ(SurfacePreset::Matte, guess(cut, EmissionResult{}));

    // Brown, fairly saturated, not too bright: wood.
    MaterialGuess::Stats wood;
    wood.hue = 30.0f;
    wood.saturation = 0.5f;
    wood.brightness = 0.4f;
    CHECK_EQ(SurfacePreset::Wood, guess(wood, EmissionResult{}));

    // Grey-blue, smooth, mid-bright: metal.
    MaterialGuess::Stats metal;
    metal.saturation = 0.05f;
    metal.busy = 0.02f;
    metal.brightness = 0.5f;
    metal.contrast = 0.1f;
    metal.blue = 0.05f;
    CHECK_EQ(SurfacePreset::Metal, guess(metal, EmissionResult{}));

    // Saturated and smooth: paint.
    MaterialGuess::Stats painted;
    painted.saturation = 0.5f;
    painted.busy = 0.02f;
    painted.brightness = 0.5f;
    painted.contrast = 0.1f;
    CHECK_EQ(SurfacePreset::Painted, guess(painted, EmissionResult{}));

    // Grey and busy, contrasty: stone; flatter: concrete.
    MaterialGuess::Stats stone;
    stone.saturation = 0.1f;
    stone.busy = 0.06f;
    stone.brightness = 0.5f;
    stone.contrast = 0.1f;
    CHECK_EQ(SurfacePreset::Stone, guess(stone, EmissionResult{}));
    stone.contrast = 0.05f;
    CHECK_EQ(SurfacePreset::Concrete, guess(stone, EmissionResult{}));

    // Everything else: matte.
    MaterialGuess::Stats matte;
    matte.saturation = 0.5f;
    matte.busy = 0.5f;
    matte.brightness = 0.5f;
    matte.contrast = 0.5f;
    CHECK_EQ(SurfacePreset::Matte, guess(matte, EmissionResult{}));
}

// ---- the job's words --------------------------------------------------------

void hires_names_test() {
    CHECK_EQ(std::string("textures/TEXTURE.007/003.png"),
             HiresTextures::relative_path(7, 3));
    CHECK_EQ(std::string("hires-esrgan-x4plus"),
             std::string(HiresTextures::mod_name));

    const auto failed = [](ToolError error) {
        return HiresJob::explain(UpscaleFailed({error, "text"}));
    };
    CHECK_EQ(std::string("THE DOWNLOAD DID NOT VERIFY"),
             failed(ToolError::Checksum));
    CHECK_EQ(std::string("DOWNLOAD FAILED: SEE LOGS/SKYNET.LOG"),
             failed(ToolError::Download));
    CHECK_EQ(std::string("DOWNLOAD FAILED: SEE LOGS/SKYNET.LOG"),
             failed(ToolError::Unpack));
    CHECK_EQ(std::string("NO VULKAN GPU OR THE UPSCALER FAILED: SEE LOGS"),
             failed(ToolError::Start));
    CHECK_EQ(std::string("NO VULKAN GPU OR THE UPSCALER FAILED: SEE LOGS"),
             failed(ToolError::Failed));
    // A source without a checksum is not one of the screen's own cases.
    CHECK_EQ(std::string("FAILED: SEE LOGS/SKYNET.LOG"),
             failed(ToolError::MissingChecksum));
    CHECK_EQ(std::string("FAILED: SEE LOGS/SKYNET.LOG"),
             HiresJob::explain(std::runtime_error("anything")));
}

}  // namespace

TEST_SUITE("upscale") {

TEST_CASE("upscale: emission lit test") {
    emission_lit_test();
}

TEST_CASE("upscale: emission classify test") {
    emission_classify_test();
}

TEST_CASE("upscale: emission mask test") {
    emission_mask_test();
}

TEST_CASE("upscale: fill holes test") {
    fill_holes_test();
}

TEST_CASE("upscale: padded test") {
    padded_test();
}

TEST_CASE("upscale: finish test") {
    finish_test();
}

TEST_CASE("upscale: relief test") {
    relief_test();
}

TEST_CASE("upscale: material measure test") {
    material_measure_test();
}

TEST_CASE("upscale: material guess test") {
    material_guess_test();
}

TEST_CASE("upscale: hires names test") {
    hires_names_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
