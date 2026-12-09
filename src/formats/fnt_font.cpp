#include "formats/fnt_font.h"

#include <utility>

namespace skynet::formats {

std::optional<FntFont> FntFont::parse(ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(header_size)) {
        return std::nullopt;
    }

    const int line_height = read_u16(bytes, 2);
    if (line_height <= 0 || line_height > max_line_height) {
        return std::nullopt;
    }

    std::vector<FntGlyph> glyphs;
    glyphs.reserve(glyph_count);
    for (int i = 0; i < glyph_count; ++i) {
        const std::size_t at = 4 + static_cast<std::size_t>(i) * 4;
        const int width = read_u16(bytes, at + 2);
        if (width > max_width) {
            return std::nullopt;
        }
        glyphs.push_back(FntGlyph{read_u16(bytes, at), width});
    }

    return FntFont(bytes.to_vector(), read_u16(bytes, 0), line_height,
                   std::move(glyphs));
}

int FntFont::resolve_index(int codepoint) const {
    const int i = index_of(codepoint);
    if (i < 0) {
        return -1;
    }
    if (codepoint >= 'a' && codepoint <= 'z' &&
        glyphs_[static_cast<std::size_t>(i)].width == 0) {
        return index_of(codepoint - 0x20);
    }
    return i;
}

int FntFont::advance(int codepoint) const {
    if (codepoint == ' ') {
        return space_advance();
    }
    const int i = resolve_index(codepoint);
    return i < 0 ? 0 : glyphs_[static_cast<std::size_t>(i)].width + 1;
}

int FntFont::row_word(int index, int row) const {
    const int offset = glyphs_[static_cast<std::size_t>(index)].data_offset +
                       row * 2;
    if (offset < 0 ||
        static_cast<std::size_t>(offset) + 1 >= bytes_.size()) {
        return 0;
    }
    return read_u16(ByteSpan{bytes_}, static_cast<std::size_t>(offset));
}

bool FntFont::pixel(int index, int x, int y) const {
    const int width = glyphs_[static_cast<std::size_t>(index)].width;
    return x >= 0 && x < width && y >= 0 && y < line_height_ &&
           ((row_word(index, y) >> (15 - x)) & 1) != 0;
}

std::vector<std::uint8_t> FntFont::glyph_bitmap(int index) const {
    const int width = glyphs_[static_cast<std::size_t>(index)].width;
    std::vector<std::uint8_t> px(
        static_cast<std::size_t>(width) *
        static_cast<std::size_t>(line_height_));
    for (int y = 0; y < line_height_; ++y) {
        const int word = row_word(index, y);
        for (int x = 0; x < width; ++x) {
            px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
               static_cast<std::size_t>(x)] =
                static_cast<std::uint8_t>((word >> (15 - x)) & 1);
        }
    }
    return px;
}

int FntFont::measure_width(std::string_view text) const {
    int width = 0;
    for (char c : text) {
        width += advance(static_cast<unsigned char>(c));
    }
    return width;
}

}  // namespace skynet::formats
