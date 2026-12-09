#pragma once

// Port of SkyNet.Game/Enhanced/EmissionClassifier.cs: which DOS texture
// records are LIGHT (strip lights, lit panels, the glowing screens on a
// console, the sodium heads of a street lamp). The DOS artists painted those
// bright; there is no light map, the pixels are the lamp. From the Godot
// port's asset_cache.gd emission() (removed with that mode):
//
//   texel lit  <=> max(luma, 0.85 * max channel) >= EMISSION_CUT
//                  (integer math, as Godot did)
//   emissive   <=> EMISSION_MIN <= lit / counted <= EMISSION_MAX
//
// Under the minimum it's a stray highlight; over the maximum it's a pale wall,
// and a glowing wall would wash the room out. The Godot scan read the ENHANCED
// image (upscaled 4x, then bilinear-resized to at most godot_scan on the long
// side); this reads the record's own indices, 1:1. Index 0 is transparent and
// left out of the count unless `count_index_zero` is set (it's black in
// SKYNET.COL, so it's never lit either way).

#include <cstdint>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/bytes.h"

namespace skynet::formats {
class Palette;
struct TextureRecord;
}  // namespace skynet::formats

namespace skynet {

/// What EmissionClassifier found in one texture record.
struct EmissionResult {
    /// The record is a light source (lamp, strip light, lit screen).
    bool emissive = false;
    /// Lit texels over counted texels (0 when none are counted).
    float lit_fraction = 0.0f;
    /// The mean colour of the lit texels, 0-1 sRGB (zero when none are lit):
    /// the lamp colour for the lights made from it later.
    retroeng::Vec3 mean_lit_colour;
    /// Texels at or above the cut.
    int lit_texels = 0;
    /// Texels counted (index 0 left out unless asked for).
    int counted_texels = 0;
    /// When asked for and the record is emissive: the record's palette indices
    /// with every unlit texel set to 0 - an index image of only the light, for
    /// the palette pipeline. Empty otherwise.
    std::vector<std::uint8_t> mask;
};

class EmissionClassifier {
public:
    /// asset_cache.gd EMISSION_CUT: the lit threshold, 0-1.
    static constexpr float emission_cut = 0.84f;
    /// asset_cache.gd EMISSION_MIN: below this lit fraction a record is not a
    /// lamp.
    static constexpr float emission_min = 0.004f;
    /// asset_cache.gd EMISSION_MAX: above this lit fraction a record is a pale
    /// wall.
    static constexpr float emission_max = 0.22f;
    /// asset_cache.gd EMISSION_SCAN: Godot's scan resolution (not used here).
    static constexpr int godot_scan = 96;
    /// The cut in 0-255 as Godot computed it: int(0.84 * 255) = 214.
    static constexpr int cut8 = static_cast<int>(emission_cut * 255.0f);

    /// Whether an 8-bit colour is lit: Godot's integer luma (77, 151, 28) / 256,
    /// raised to 85 % of the brightest channel when that is more (a saturated
    /// warning strip counts as a lamp at a lower brightness than a white one),
    /// at or above cut8.
    static bool is_lit(std::uint8_t r, std::uint8_t g, std::uint8_t b);
    /// is_lit() at a cut of 0-255.
    static bool is_lit(std::uint8_t r, std::uint8_t g, std::uint8_t b, int cut);

    /// The lit flag of every palette index (index 0 included; the caller skips
    /// it).
    static std::vector<bool> lit_table(const formats::Palette& palette);
    /// lit_table() at a cut of 0-1 (a texture just under the cut, made a lamp
    /// by name).
    static std::vector<bool> lit_table(const formats::Palette& palette,
                                       float cut);

    /// Classifies a record's palette-index pixels.
    static EmissionResult classify(formats::ByteSpan pixels,
                                   const formats::Palette& palette,
                                   bool want_mask = false,
                                   bool count_index_zero = false);

    /// Classifies a record with a lit_table() made once for the palette.
    static EmissionResult classify(formats::ByteSpan pixels,
                                   const formats::Palette& palette,
                                   const std::vector<bool>& lit_table,
                                   bool want_mask = false,
                                   bool count_index_zero = false);

    /// Classifies a TEXTURE.NNN record (its first frame); an empty record is
    /// not emissive.
    static EmissionResult classify(const formats::TextureRecord& record,
                                   const formats::Palette& palette,
                                   const std::vector<bool>& lit_table,
                                   bool want_mask = false);
};

}  // namespace skynet
