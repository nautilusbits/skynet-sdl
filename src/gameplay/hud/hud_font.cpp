#include "gameplay/hud/hud_font.h"

#include <cstdio>
#include <cstdint>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "formats/bytes.h"
#include "formats/game_data.h"

namespace skynet::hud {

std::string font_file_name(int font) {
    char name[32];
    std::snprintf(name, sizeof(name), "FONT%04d.FNT", font);
    return name;
}

int hi_res_font(int font) {
    switch (font) {
        case 0:
            return 8;
        case 1:
            return 9;
        case 4:
            return 10;
        case 7:
            return 11;
        default:
            return font;
    }
}

std::string dos_utf8(std::string_view dos) {
    // Latin-1 to UTF-8 (RFC 3629): ASCII stays, the rest takes two bytes,
    // e.g. 0x8F -> C2 8F.
    constexpr unsigned ascii_end = 0x80;
    constexpr unsigned lead_two = 0xC0;
    constexpr unsigned trail = 0x80;
    constexpr unsigned trail_bits = 0x3F;
    constexpr int trail_shift = 6;

    std::string utf8;
    utf8.reserve(dos.size() * 2);
    for (const char c : dos) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < ascii_end) {
            utf8.push_back(c);
            continue;
        }

        utf8.push_back(static_cast<char>(lead_two | (byte >> trail_shift)));
        utf8.push_back(static_cast<char>(trail | (byte & trail_bits)));
    }
    return utf8;
}

std::string font_text(std::string_view text, TextOrigin origin) {
    if (origin == TextOrigin::utf8) {
        return std::string(text);
    }
    return dos_utf8(text);
}

int dos_advance(const retroeng::render::BitmapFont& font, char c) {
    return font.advance(static_cast<unsigned char>(c));
}

retroeng::render::BitmapFont from_fnt(const formats::FntFont& fnt) {
    std::vector<retroeng::render::BitmapGlyphSource> glyphs;
    glyphs.reserve(static_cast<std::size_t>(formats::FntFont::glyph_count));
    for (int cp = formats::FntFont::first_codepoint;
         cp < formats::FntFont::first_codepoint + formats::FntFont::glyph_count;
         ++cp) {
        const int i = fnt.resolve_index(cp);
        if (i >= 0 && fnt.glyphs()[static_cast<std::size_t>(i)].width > 0) {
            retroeng::render::BitmapGlyphSource source;
            source.codepoint = cp;
            source.width =
                fnt.glyphs()[static_cast<std::size_t>(i)].width;
            source.bits = fnt.glyph_bitmap(i);
            glyphs.push_back(std::move(source));
        }
    }

    return retroeng::render::BitmapFont::build(fnt.line_height(),
                                               fnt.space_advance(), glyphs,
                                               1);
}

std::optional<retroeng::render::BitmapFont> load_font(
    const formats::GameData& data, std::string_view name) {
    const std::string path = data.front_path(name);
    if (!retroeng::file_exists(path)) {
        return std::nullopt;
    }

    const auto handle = retroeng::FileHandle::open_read(path);
    std::vector<std::uint8_t> bytes(
        static_cast<std::size_t>(handle->size()));
    if (!bytes.empty()) {
        handle->read_at(0, bytes.data(), bytes.size());
    }

    const auto fnt =
        formats::FntFont::parse(formats::ByteSpan{bytes.data(), bytes.size()});
    return fnt ? std::optional<retroeng::render::BitmapFont>(from_fnt(*fnt))
               : std::nullopt;
}

}  // namespace skynet::hud
