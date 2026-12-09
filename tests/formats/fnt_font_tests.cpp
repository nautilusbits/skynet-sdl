#include "support/test_support.h"

#include <vector>

#include "formats/fnt_font.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::FntFont;

namespace {

void put_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

/// A font with an 'A' (3 wide, rows 010/101/111), a '!' and an empty 'a' slot.
std::vector<std::uint8_t> font(int line_height = 3, int width_a = 3) {
    std::vector<std::uint8_t> bytes;
    put_u16(bytes, 4);
    put_u16(bytes, static_cast<std::uint16_t>(line_height));

    int data = FntFont::header_size;
    for (int i = 0; i < FntFont::glyph_count; ++i) {
        const int codepoint = FntFont::first_codepoint + i;
        put_u16(bytes, static_cast<std::uint16_t>(data + i * 32));
        put_u16(bytes, static_cast<std::uint16_t>(
                           codepoint == 'A' ? width_a : codepoint == '!' ? 1 : 0));
    }

    for (int i = 0; i < FntFont::glyph_count; ++i) {
        const int codepoint = FntFont::first_codepoint + i;
        int rows[3] = {0, 0, 0};
        int count = 0;
        if (codepoint == 'A') {
            rows[0] = 0b010 << 13;
            rows[1] = 0b101 << 13;
            rows[2] = 0b111 << 13;
            count = 3;
        } else if (codepoint == '!') {
            rows[0] = 0x8000;
            rows[1] = 0;
            rows[2] = 0x8000;
            count = 3;
        }
        for (int r = 0; r < 16; ++r) {
            put_u16(bytes, static_cast<std::uint16_t>(r < count ? rows[r] : 0));
        }
    }
    return bytes;
}

}  // namespace

TEST_SUITE("fnt_font") {

TEST_CASE("fnt_font: all") {
    // Parses header, table and bits high bit first.
    {
        const std::vector<std::uint8_t> bytes = font();
        const auto parsed = FntFont::parse(ByteSpan{bytes});
        CHECK(parsed.has_value());
        CHECK_EQ(4, parsed->em_width());
        CHECK_EQ(3, parsed->line_height());

        const int a = FntFont::index_of('A');
        CHECK_EQ(3, parsed->glyphs()[static_cast<std::size_t>(a)].width);
        const std::vector<std::uint8_t> expect = {0, 1, 0, 1, 0, 1, 1, 1, 1};
        CHECK(parsed->glyph_bitmap(a) == expect);
        CHECK(parsed->pixel(a, 1, 0));
        CHECK(!parsed->pixel(a, 3, 2));
        CHECK_EQ(8644u, bytes.size());
    }

    // Lower case borrows an empty slot and space uses the em width.
    {
        const std::vector<std::uint8_t> bytes = font();
        const auto f = FntFont::parse(ByteSpan{bytes});
        CHECK(f.has_value());
        CHECK_EQ(FntFont::index_of('A'), f->resolve_index('a'));
        CHECK_EQ(4, f->advance('a'));
        CHECK_EQ(4, f->advance(' '));
        CHECK_EQ(2, f->advance('!'));
        CHECK_EQ(-1, FntFont::index_of(0x20));
        CHECK_EQ(-1, FntFont::index_of(0x111));
        CHECK_EQ(4 + 4 + 2, f->measure_width("A !"));
    }

    // Rejects short files, bad line heights and wide glyphs.
    {
        const std::vector<std::uint8_t> short_bytes(100);
        CHECK(!FntFont::parse(ByteSpan{short_bytes}).has_value());
        const std::vector<std::uint8_t> zero = font(0);
        CHECK(!FntFont::parse(ByteSpan{zero}).has_value());
        const std::vector<std::uint8_t> tall = font(17);
        CHECK(!FntFont::parse(ByteSpan{tall}).has_value());
        const std::vector<std::uint8_t> wide = font(3, 17);
        CHECK(!FntFont::parse(ByteSpan{wide}).has_value());
        const std::vector<std::uint8_t> widest = font(3, 16);
        CHECK(FntFont::parse(ByteSpan{widest}).has_value());
    }

    // Rows past the end of the file read as blank.
    {
        const std::vector<std::uint8_t> bytes = font();
        const auto f = FntFont::parse(ByteSpan{bytes}.slice(0, FntFont::header_size + 2));
        CHECK(f.has_value());
        CHECK_EQ(0x8000, f->row_word(0, 0));
        CHECK_EQ(0, f->row_word(0, 1));
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
