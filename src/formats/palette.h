#pragma once

// Port of SkyNet.Formats/Palette.cs: the 256-colour .COL palettes and the
// 64x256 haze/shade tables (HAZE.NNN, SHADE.NNN).

#include <cstdint>
#include <optional>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// A 256-colour palette expanded to 8-bit RGB. On disk: 768 bytes of RGB, 776
/// (8-byte header + RGB), or anything longer, of which the last 768 bytes are
/// taken. Components are 6-bit VGA DAC values when every byte is at most 63,
/// expanded with (c << 2) | (c >> 4); otherwise they are already 8-bit.
class Palette {
public:
    static constexpr int colors = 256;
    static constexpr int raw_size = 768;

    /// Parses a .COL file; nullopt when it is shorter than 768 bytes.
    static std::optional<Palette> parse(ByteSpan bytes);

    /// 768 bytes, R G B per index, 8 bits each.
    const std::vector<std::uint8_t>& rgb() const { return rgb_; }

    /// True when the file held 6-bit DAC values.
    bool was_six_bit() const { return six_bit_; }

    std::uint8_t r(int index) const { return rgb_[static_cast<std::size_t>(index) * 3]; }
    std::uint8_t g(int index) const { return rgb_[static_cast<std::size_t>(index) * 3 + 1]; }
    std::uint8_t b(int index) const { return rgb_[static_cast<std::size_t>(index) * 3 + 2]; }

    /// The colour as 0xAARRGGBB, opaque (alpha 0 for index 0 when
    /// `transparent_zero`).
    std::uint32_t argb(int index, bool transparent_zero = false) const;

    bool operator==(const Palette& other) const {
        return six_bit_ == other.six_bit_ && rgb_ == other.rgb_;
    }

private:
    Palette(std::vector<std::uint8_t> rgb, bool six_bit)
        : rgb_(std::move(rgb)), six_bit_(six_bit) {}

    std::vector<std::uint8_t> rgb_;
    bool six_bit_ = false;
};

/// HAZE.000: the outdoor depth-cue table, 64 rows of 256 bytes. Row `s` maps
/// every palette index to its shaded index at cue step `s`; row 0 maps
/// everything to index 31.
class HazeTable {
public:
    static constexpr int steps = 64;
    static constexpr int size = steps * 256;
    /// The colour every pixel reaches at row 0 (the Godot port's HAZE_INDEX).
    static constexpr int haze_index = 31;

    /// Parses HAZE.NNN / SHADE.NNN-style 64x256 tables; nullopt unless exactly
    /// 16384 bytes.
    static std::optional<HazeTable> parse(ByteSpan bytes);

    ByteSpan row(int step) const {
        return ByteSpan{table_.data() + static_cast<std::size_t>(step) * 256, 256};
    }

    std::uint8_t map(int step, int index) const {
        return table_[static_cast<std::size_t>(step) * 256 +
                      static_cast<std::size_t>(index)];
    }

    /// The table for drawing with `used` when it was made for `made`: every step
    /// landing on an index the two palettes colour differently goes to the
    /// nearest colour (of `made`'s at that index) among the indices they agree
    /// on, 0 aside.
    HazeTable repoint(const Palette& made, const Palette& used) const;

    const std::vector<std::uint8_t>& bytes() const { return table_; }

private:
    explicit HazeTable(std::vector<std::uint8_t> table)
        : table_(std::move(table)) {}

    /// The index other than 0 nearest `c` that both palettes colour alike.
    static int nearest(int r, int g, int b, const Palette& made,
                       const Palette& used);

    std::vector<std::uint8_t> table_;
};

}  // namespace skynet::formats
