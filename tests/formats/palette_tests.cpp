#include "support/test_support.h"

#include <vector>

#include "formats/palette.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::HazeTable;
using skynet::formats::Palette;

namespace {

const Palette& as_palette(const std::optional<Palette>& palette) {
    return *palette;
}

void set(std::vector<std::uint8_t>& rgb, int index, std::uint8_t r,
         std::uint8_t g, std::uint8_t b) {
    rgb[static_cast<std::size_t>(index) * 3] = r;
    rgb[static_cast<std::size_t>(index) * 3 + 1] = g;
    rgb[static_cast<std::size_t>(index) * 3 + 2] = b;
}

}  // namespace

TEST_SUITE("palette") {

TEST_CASE("palette: all") {
    // Six-bit values expand by replicating the top bits.
    {
        std::vector<std::uint8_t> raw(768);
        raw[0] = 63;
        raw[1] = 32;
        raw[2] = 1;
        const auto palette = Palette::parse(ByteSpan{raw});
        CHECK(palette.has_value());
        CHECK(as_palette(palette).was_six_bit());
        CHECK_EQ(255, static_cast<int>(as_palette(palette).r(0)));
        CHECK_EQ(130, static_cast<int>(as_palette(palette).g(0)));
        CHECK_EQ(4, static_cast<int>(as_palette(palette).b(0)));
    }

    // Any value above 63 means eight-bit.
    {
        std::vector<std::uint8_t> raw(768);
        raw[0] = 63;
        raw[767] = 64;
        const auto palette = Palette::parse(ByteSpan{raw});
        CHECK(palette.has_value());
        CHECK(!as_palette(palette).was_six_bit());
        CHECK_EQ(63, static_cast<int>(as_palette(palette).rgb()[0]));
        CHECK_EQ(64, static_cast<int>(as_palette(palette).rgb()[767]));
    }

    // Header and trailing layouts.
    {
        std::vector<std::uint8_t> f776(776);
        f776[0] = 200;  // header byte: neither read nor counted
        f776[8] = 10;
        const auto palette = Palette::parse(ByteSpan{f776});
        CHECK(palette.has_value());
        CHECK(as_palette(palette).was_six_bit());
        CHECK_EQ(40, static_cast<int>(as_palette(palette).rgb()[0]));

        std::vector<std::uint8_t> f800(800);
        f800[32] = 1;
        const auto longer = Palette::parse(ByteSpan{f800});
        CHECK(longer.has_value());
        CHECK_EQ(4, static_cast<int>(as_palette(longer).rgb()[0]));

        std::vector<std::uint8_t> too_short(767);
        CHECK(!Palette::parse(ByteSpan{too_short}).has_value());
    }

    // ARGB and transparent zero.
    {
        std::vector<std::uint8_t> raw(768);
        raw[0] = 63;
        const auto palette = Palette::parse(ByteSpan{raw});
        CHECK(palette.has_value());
        CHECK_EQ(0xFFFF0000u, as_palette(palette).argb(0));
        CHECK_EQ(0x00FF0000u, as_palette(palette).argb(0, true));
    }

    // Haze needs exactly 64 rows.
    {
        std::vector<std::uint8_t> small(100);
        CHECK(!HazeTable::parse(ByteSpan{small}).has_value());

        std::vector<std::uint8_t> t(HazeTable::size);
        t[5 * 256 + 7] = 42;
        const auto haze = HazeTable::parse(ByteSpan{t});
        CHECK(haze.has_value());
        CHECK_EQ(42, static_cast<int>(haze->map(5, 7)));
    }

    // Haze steps off the entries the palette repaints.
    {
        std::vector<std::uint8_t> made(768);
        set(made, 18, 51, 51, 53);
        set(made, 23, 51, 51, 51);
        set(made, 40, 200, 10, 10);
        std::vector<std::uint8_t> used = made;
        used[18 * 3] = 150;
        used[18 * 3 + 1] = 16;
        used[18 * 3 + 2] = 9;

        std::vector<std::uint8_t> t(HazeTable::size);
        t[50 * 256 + 91] = 18;
        t[50 * 256 + 92] = 23;
        const auto haze = HazeTable::parse(ByteSpan{t});
        CHECK(haze.has_value());

        const auto made_palette = Palette::parse(ByteSpan{made});
        const auto used_palette = Palette::parse(ByteSpan{used});
        CHECK(made_palette.has_value());
        CHECK(used_palette.has_value());

        const HazeTable fixed = haze->repoint(*made_palette, *used_palette);
        CHECK_EQ(23, static_cast<int>(fixed.map(50, 91)));
        CHECK_EQ(23, static_cast<int>(fixed.map(50, 92)));
        CHECK_EQ(0, static_cast<int>(fixed.map(50, 93)));

        CHECK_EQ(18, static_cast<int>(
                         haze->repoint(*made_palette, *made_palette).map(50, 91)));
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
