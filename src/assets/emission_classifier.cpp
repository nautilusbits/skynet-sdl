#include "assets/emission_classifier.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "formats/palette.h"
#include "formats/texture_bank.h"

namespace skynet {

bool EmissionClassifier::is_lit(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    return is_lit(r, g, b, cut8);
}

bool EmissionClassifier::is_lit(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                                int cut) {
    const int luma = (static_cast<int>(r) * 77 + static_cast<int>(g) * 151 +
                      static_cast<int>(b) * 28) >>
                     8;
    const int top = std::max({static_cast<int>(r), static_cast<int>(g),
                              static_cast<int>(b)}) *
                    85 / 100;
    return std::max(luma, top) >= cut;
}

std::vector<bool> EmissionClassifier::lit_table(
    const formats::Palette& palette) {
    return lit_table(palette, emission_cut);
}

std::vector<bool> EmissionClassifier::lit_table(const formats::Palette& palette,
                                                float cut) {
    const int cut_255 = static_cast<int>(static_cast<double>(cut) * 255.0);
    std::vector<bool> lit(static_cast<std::size_t>(formats::Palette::colors));
    for (int i = 0; i < formats::Palette::colors; ++i) {
        lit[static_cast<std::size_t>(i)] = is_lit(
            palette.r(i), palette.g(i), palette.b(i), cut_255);
    }
    return lit;
}

EmissionResult EmissionClassifier::classify(formats::ByteSpan pixels,
                                            const formats::Palette& palette,
                                            bool want_mask,
                                            bool count_index_zero) {
    return classify(pixels, palette, lit_table(palette), want_mask,
                    count_index_zero);
}

EmissionResult EmissionClassifier::classify(
    formats::ByteSpan pixels, const formats::Palette& palette,
    const std::vector<bool>& lit_table, bool want_mask,
    bool count_index_zero) {
    EmissionResult result;
    std::int64_t red = 0;
    std::int64_t green = 0;
    std::int64_t blue = 0;
    for (const std::uint8_t index : pixels) {
        if (index == 0 && !count_index_zero) {
            continue;
        }

        ++result.counted_texels;
        // Index 0 counts (when asked) but never lights: Godot's colour 0 was
        // black.
        if (index == 0 || !lit_table[static_cast<std::size_t>(index)]) {
            continue;
        }

        ++result.lit_texels;
        red += palette.r(index);
        green += palette.g(index);
        blue += palette.b(index);
    }

    result.lit_fraction =
        result.counted_texels > 0
            ? static_cast<float>(result.lit_texels) /
                  static_cast<float>(result.counted_texels)
            : 0.0f;
    result.emissive = result.counted_texels > 0 &&
                      result.lit_fraction >= emission_min &&
                      result.lit_fraction <= emission_max;
    if (result.lit_texels > 0) {
        const float scale =
            1.0f / (static_cast<float>(result.lit_texels) * 255.0f);
        result.mean_lit_colour = {static_cast<float>(red) * scale,
                                  static_cast<float>(green) * scale,
                                  static_cast<float>(blue) * scale};
    }

    if (want_mask && result.emissive) {
        result.mask.resize(pixels.size);
        for (std::size_t i = 0; i < pixels.size; ++i) {
            const std::uint8_t index = pixels[i];
            result.mask[i] =
                index != 0 && lit_table[static_cast<std::size_t>(index)]
                    ? index
                    : 0;
        }
    }
    return result;
}

EmissionResult EmissionClassifier::classify(
    const formats::TextureRecord& record, const formats::Palette& palette,
    const std::vector<bool>& lit_table, bool want_mask) {
    if (record.is_empty()) {
        return EmissionResult{};
    }
    const std::size_t size =
        static_cast<std::size_t>(record.width) *
        static_cast<std::size_t>(record.height);
    return classify(
        formats::ByteSpan(record.pixels.data(),
                          std::min(record.pixels.size(), size)),
        palette, lit_table, want_mask);
}

}  // namespace skynet
