#include "support/test_support.h"

#include <vector>

#include "formats/cfa_file.h"
#include "formats/img_file.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::CfaFile;
using skynet::formats::CfaLayout;
using skynet::formats::ImgFile;

namespace {

void u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
    }
}

void bytes_of(std::vector<std::uint8_t>& to,
              std::initializer_list<std::uint8_t> values) {
    to.insert(to.end(), values.begin(), values.end());
}

std::vector<std::uint8_t> img(std::uint16_t x, std::uint16_t y,
                              std::uint16_t width, std::uint16_t height,
                              std::uint16_t compression,
                              std::uint16_t record_size,
                              std::initializer_list<std::uint8_t> pixels) {
    std::vector<std::uint8_t> bytes;
    u16(bytes, x);
    u16(bytes, y);
    u16(bytes, width);
    u16(bytes, height);
    u16(bytes, compression);
    u16(bytes, record_size);
    bytes_of(bytes, pixels);
    return bytes;
}

std::vector<std::uint8_t> hires(std::uint32_t width, std::uint32_t height,
                                const std::vector<std::vector<std::uint8_t>>& frames) {
    std::vector<std::uint8_t> bytes;
    u32(bytes, 10);
    u32(bytes, 20);
    u32(bytes, width);
    u32(bytes, height);
    for (int i = 0; i < 24; ++i) {
        bytes.push_back(0);
    }
    u32(bytes, static_cast<std::uint32_t>(frames.size()));
    std::size_t offset = CfaFile::hires_header + 4 * frames.size();
    for (const auto& frame : frames) {
        u32(bytes, static_cast<std::uint32_t>(offset));
        offset += frame.size();
    }
    for (const auto& frame : frames) {
        bytes.insert(bytes.end(), frame.begin(), frame.end());
    }
    return bytes;
}

bool same(const std::vector<std::uint8_t>& a,
          const std::vector<std::uint8_t>& b) {
    return a == b;
}

}  // namespace

TEST_SUITE("img_cfa") {

TEST_CASE("img_cfa: all") {
    // Img reads header and raw pixels.
    {
        const std::vector<std::uint8_t> bytes =
            img(5, 7, 3, 2, 0, 99, {1, 2, 3, 4, 5, 6});
        const auto image = ImgFile::parse(ByteSpan{bytes});
        CHECK(image.has_value());
        CHECK_EQ(5, image->x());
        CHECK_EQ(7, image->y());
        CHECK_EQ(3, image->width());
        CHECK_EQ(2, image->height());
        CHECK_EQ(99, image->record_size());
        CHECK_EQ(6, static_cast<int>(image->at(2, 1)));
        CHECK(image->pixels() == std::vector<std::uint8_t>({1, 2, 3, 4, 5, 6}));
    }

    // Img rejects compressed, short and empty.
    {
        CHECK(!ImgFile::parse(ByteSpan{img(0, 0, 2, 2, 1, 0, {0, 0, 0, 0})})
                   .has_value());
        CHECK(!ImgFile::parse(ByteSpan{img(0, 0, 2, 2, 0, 0, {0, 0, 0})})
                   .has_value());
        CHECK(!ImgFile::parse(ByteSpan{img(0, 0, 0, 2, 0, 0, {})}).has_value());
        const std::vector<std::uint8_t> short_bytes(11);
        CHECK(!ImgFile::parse(ByteSpan{short_bytes}).has_value());
    }

    // Cfa low layout decodes literals and runs.
    {
        std::vector<std::uint8_t> bytes;
        u16(bytes, 4);
        u16(bytes, 2);
        for (int i = 0; i < 7; ++i) {
            bytes.push_back(0);
        }
        bytes.push_back(2);  // frame count at +11
        u16(bytes, 16);
        u16(bytes, 22);
        bytes.push_back(2);
        bytes_of(bytes, {1, 2, 3});
        bytes.push_back(0x84);
        bytes.push_back(9);
        bytes.push_back(0x87);
        bytes.push_back(7);

        const auto cfa = CfaFile::parse(ByteSpan{bytes});
        CHECK(cfa.has_value());
        CHECK(cfa->layout() == CfaLayout::Low);
        CHECK_EQ(4, cfa->width());
        CHECK_EQ(2, cfa->height());
        CHECK_EQ(2u, cfa->frames().size());
        CHECK(same(cfa->frames()[0], {1, 2, 3, 9, 9, 9, 9, 9}));
        CHECK(same(cfa->frames()[1], std::vector<std::uint8_t>(8, 7)));
    }

    // Cfa low layout leaves unreached pixels zero and clips runs.
    {
        std::vector<std::uint8_t> bytes;
        u16(bytes, 3);
        u16(bytes, 1);
        for (int i = 0; i < 7; ++i) {
            bytes.push_back(0);
        }
        bytes.push_back(1);
        u16(bytes, 14);
        bytes.push_back(0xFF);
        bytes.push_back(4);
        const auto full = CfaFile::parse(ByteSpan{bytes});
        CHECK(full.has_value());
        CHECK(same(full->frames()[0], {4, 4, 4}));

        std::vector<std::uint8_t> cut;
        u16(cut, 3);
        u16(cut, 1);
        for (int i = 0; i < 7; ++i) {
            cut.push_back(0);
        }
        cut.push_back(1);
        u16(cut, 14);
        cut.push_back(5);
        cut.push_back(6);
        const auto clipped = CfaFile::parse(ByteSpan{cut});
        CHECK(clipped.has_value());
        CHECK(same(clipped->frames()[0], {6, 0, 0}));
    }

    // Cfa hi-res layout is told apart by its first offset.
    {
        std::vector<std::uint8_t> bytes =
            hires(3, 2, {{1, 2, 5, 6, 3, 0}});
        CHECK_EQ(1, CfaFile::hires_frame_count(ByteSpan{bytes}));
        const auto cfa = CfaFile::parse(ByteSpan{bytes});
        CHECK(cfa.has_value());
        CHECK(cfa->layout() == CfaLayout::Hires);
        CHECK_EQ(10, cfa->x());
        CHECK_EQ(20, cfa->y());
        CHECK(same(cfa->frames()[0], {0, 5, 6, 0, 0, 0}));

        bytes[CfaFile::hires_header] ^= 4;
        CHECK(!CfaFile::is_hires(ByteSpan{bytes}));
    }

    // Cfa hi-res frames stop at the next offset and reject huge sizes.
    {
        std::vector<std::uint8_t> bytes =
            hires(2, 2, {{0, 1, 7}, {0, 2, 8, 9, 0, 2, 1, 2}});
        const auto cfa = CfaFile::parse(ByteSpan{bytes});
        CHECK(cfa.has_value());
        CHECK(same(cfa->frames()[0], {7, 0, 0, 0}));
        CHECK(same(cfa->frames()[1], {8, 9, 1, 2}));

        CHECK(!CfaFile::parse(ByteSpan{hires(4096, 4096, {{0, 0}})}).has_value());

        std::vector<std::uint8_t> low;
        u16(low, 2048);
        u16(low, 2048);
        for (int i = 0; i < 7; ++i) {
            low.push_back(0);
        }
        low.push_back(9);
        for (int i = 0; i < 20; ++i) {
            low.push_back(0);
        }
        CHECK(!CfaFile::parse(ByteSpan{low}).has_value());
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
