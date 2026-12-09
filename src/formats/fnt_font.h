#pragma once

// Port of SkyNet.Formats/FntFont.cs: FONT00NN.FNT, the XnGine 1-bit bitmap
// fonts. Header `u16 em width, u16 line height`, then 240 entries
// `{u16 data offset, u16 width}` for codepoints 0x21..0x110, then the glyphs,
// each line-height rows of one u16 (32-byte stride); column c is set when bit
// 15 - c of the row word is 1. Space has no glyph; its advance is the em width
// (at least 2).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One entry of a font's glyph table: the file offset of its rows and its
/// width in pixels.
struct FntGlyph {
    int data_offset = 0;
    int width = 0;

    bool operator==(const FntGlyph& other) const {
        return data_offset == other.data_offset && width == other.width;
    }
};

class FntFont {
public:
    static constexpr int glyph_count = 240;
    static constexpr int first_codepoint = 0x21;
    static constexpr int header_size = 4 + glyph_count * 4;
    static constexpr int max_width = 16;
    static constexpr int max_line_height = 16;

    /// Parses a font; nullopt when shorter than the table, the line height is 0
    /// or above 16, or a glyph is wider than 16.
    static std::optional<FntFont> parse(ByteSpan bytes);

    int em_width() const { return em_width_; }
    int line_height() const { return line_height_; }
    /// The 240 table entries; index = codepoint - 0x21.
    const std::vector<FntGlyph>& glyphs() const { return glyphs_; }

    /// The advance of a space: the em width, at least 2.
    int space_advance() const { return em_width_ > 2 ? em_width_ : 2; }

    /// Table index of a codepoint, or -1 outside 0x21..0x110.
    static int index_of(int codepoint) {
        const int i = codepoint - first_codepoint;
        return i >= 0 && i < glyph_count ? i : -1;
    }

    /// The table index used to draw `codepoint`: a lower-case letter whose slot
    /// is empty (width 0) borrows its capital; -1 when there is no entry.
    int resolve_index(int codepoint) const;

    /// Pixels a glyph advances: its width + 1, or space_advance() for a space;
    /// 0 when absent.
    int advance(int codepoint) const;

    /// Row word `row` of glyph `index`; 0 when the row lies past the end.
    int row_word(int index, int row) const;

    bool pixel(int index, int x, int y) const;

    /// Glyph `index` as width x line-height bytes, 1 = set, row-major.
    std::vector<std::uint8_t> glyph_bitmap(int index) const;

    /// Width in pixels of a string drawn glyph after glyph (advances summed).
    int measure_width(std::string_view text) const;

private:
    FntFont(std::vector<std::uint8_t> bytes, int em_width, int line_height,
            std::vector<FntGlyph> glyphs)
        : bytes_(std::move(bytes)),
          em_width_(em_width),
          line_height_(line_height),
          glyphs_(std::move(glyphs)) {}

    std::vector<std::uint8_t> bytes_;
    int em_width_ = 0;
    int line_height_ = 0;
    std::vector<FntGlyph> glyphs_;
};

}  // namespace skynet::formats
