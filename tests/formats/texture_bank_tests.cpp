#include "support/test_support.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/texture_bank.h"
#include "formats/texture_stack.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::TextureBank;
using skynet::formats::TextureRecord;
using skynet::formats::TextureStack;

namespace {

/// Header (count, 16-byte name, 8 bytes) and the outer table; each record =
/// (byte +0, byte +1, u32 descriptor offset, 14 bytes).
Bytes header(std::string_view name,
             std::initializer_list<std::pair<int, std::uint32_t>> records) {
    Bytes bytes;
    bytes.u16(static_cast<int>(records.size()));
    std::string padded(name);
    padded.resize(16, ' ');
    bytes.ascii(padded);
    bytes.pad_to(26);
    for (const auto& record : records) {
        bytes.u8(0).u8(record.first).u32(record.second).zeros(14);
    }
    return bytes;
}

void descriptor(Bytes& bytes, int width, int height, std::uint32_t pixel_rel,
                int row_gap, int depth, int ms = 0) {
    bytes.u32(0).u16(width).u16(height).u16(0).zeros(4).u32(pixel_rel).u16(
        row_gap).u16(depth).u16(ms).zeros(4);
}

}  // namespace

TEST_SUITE("texture_bank") {

TEST_CASE("texture_bank: all") {
    // Flat colour reads the record's own byte and the table may end at the
    // file end.
    {
        Bytes file = header("Solid", {{5, 0}, {9, 0}, {77, 0}});
        CHECK_EQ(static_cast<std::size_t>(26 + 60), file.size());
        const std::optional<TextureBank> bank =
            TextureBank::parse(ByteSpan{file.data()});
        CHECK(bank.has_value());
        if (bank) {
            CHECK_EQ(std::string("Solid"), bank->name());
            CHECK_EQ(3u, bank->records().size());
            if (bank->records().size() == 3) {
                CHECK_EQ(5, bank->records()[0].pixels[0]);
                CHECK_EQ(9, bank->records()[1].pixels[0]);
                CHECK_EQ(77, bank->records()[2].pixels[0]);
            }
            for (const TextureRecord& record : bank->records()) {
                CHECK_EQ(1, record.width);
                CHECK_EQ(1, record.height);
            }
        }

        const std::optional<TextureBank> cut = TextureBank::parse(
            ByteSpan{file.data().data(), file.size() - 1});
        CHECK(cut.has_value());
        if (cut) {
            CHECK_EQ(2u, cut->records().size());  // ro + 18 > size drops the last
        }
    }

    // Four wall records interleave at stride width + row gap.
    {
        constexpr int width = 4;
        constexpr int height = 3;
        constexpr int gap = 12;
        constexpr int stride = width + gap;
        const int desc_base = 26 + 4 * 20;
        const int buffer = desc_base + 4 * 28;
        Bytes bytes = header("walls",
                             {{0, static_cast<std::uint32_t>(desc_base)},
                              {0, static_cast<std::uint32_t>(desc_base + 28)},
                              {0, static_cast<std::uint32_t>(desc_base + 56)},
                              {0, static_cast<std::uint32_t>(desc_base + 84)}});
        for (int k = 0; k < 4; ++k) {
            descriptor(bytes, width, height,
                       static_cast<std::uint32_t>(
                           buffer + k * width - (desc_base + 28 * k)),
                       gap, 1);
        }
        for (int i = 0; i < height * stride; ++i) {
            bytes.u8(i);
        }

        const std::optional<TextureBank> bank =
            TextureBank::parse(ByteSpan{bytes.data()});
        CHECK(bank.has_value());
        if (bank) {
            CHECK_EQ(4u, bank->records().size());
            for (int k = 0; k < 4 && k < static_cast<int>(bank->records().size());
                 ++k) {
                const TextureRecord& record = bank->records()[static_cast<std::size_t>(k)];
                CHECK_EQ(width, record.width);
                CHECK_EQ(height, record.height);
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < width; ++x) {
                        CHECK_EQ(y * stride + k * width + x,
                                 record.pixels[static_cast<std::size_t>(y) *
                                                   width +
                                               static_cast<std::size_t>(x)]);
                    }
                }
            }
        }
    }

    // Sprite transparency runs leave index zero and drop pixels past width.
    {
        const int desc = 26 + 20;
        Bytes bytes = header("sprite", {{0, static_cast<std::uint32_t>(desc)}});
        descriptor(bytes, 9, 9, 28, 0, 1, 100);
        bytes.u32(4);                        // frame table: frame 0 at +4
        bytes.u16(4).u16(2);                 // W 4, H 2
        bytes.u8(1).u8(2).u8(11).u8(12).u8(1).u8(0);  // row 0: . 11 12 .
        bytes.u8(2).u8(3).u8(21).u8(22).u8(23);       // row 1: . . 21 22, 23 past W
        bytes.zeros(40);                     // the last frame runs to the file end

        const std::optional<TextureBank> bank =
            TextureBank::parse(ByteSpan{bytes.data()});
        CHECK(bank.has_value());
        if (bank && !bank->records().empty()) {
            const TextureRecord& record = bank->records()[0];
            CHECK_EQ(4, record.width);
            CHECK_EQ(2, record.height);
            CHECK(record.pixels ==
                  std::vector<std::uint8_t>({0, 11, 12, 0, 0, 0, 21, 22}));
            CHECK_EQ(1, record.depth);
            CHECK_EQ(100, record.ms_per_frame);
        }
    }

    // Uncompressed sprite frames and a frame list.
    {
        const int desc = 26 + 20;
        Bytes bytes = header("anim", {{0, static_cast<std::uint32_t>(desc)}});
        descriptor(bytes, 2, 2, 28, 0, 2, 50);
        const int f0 = 8;
        const int f1 = f0 + 4 + 2 * 4;  // each frame: header + H*(W+2)
        bytes.u32(static_cast<std::uint32_t>(f0)).u32(static_cast<std::uint32_t>(f1));
        bytes.u16(2).u16(2).u8(0).u8(0).u8(1).u8(2).u8(0).u8(0).u8(3).u8(4);
        bytes.u16(2).u16(2).u8(0).u8(0).u8(5).u8(6).u8(0).u8(0).u8(7).u8(8);

        const std::vector<std::uint8_t> file = bytes.data();
        const std::optional<TextureBank> bank = TextureBank::parse(ByteSpan{file});
        CHECK(bank.has_value());
        if (bank && !bank->records().empty()) {
            const TextureRecord& record = bank->records()[0];
            CHECK(record.pixels ==
                  std::vector<std::uint8_t>({1, 2, 3, 4}));
            CHECK_EQ(2, record.depth);
        }
        const std::vector<TextureRecord> frames =
            TextureBank::parse_record_frames(ByteSpan{file}, 0);
        CHECK_EQ(2u, frames.size());
        if (frames.size() == 2) {
            CHECK(frames[1].pixels ==
                  std::vector<std::uint8_t>({5, 6, 7, 8}));
        }
    }

    // A bad record keeps its slot.
    {
        Bytes bytes = header("mixed", {{0, 100000}, {42, 0}, {0, 0}});
        const std::optional<TextureBank> bank =
            TextureBank::parse(ByteSpan{bytes.data()});
        CHECK(bank.has_value());
        if (bank) {
            CHECK_EQ(3u, bank->records().size());
            if (bank->records().size() == 3) {
                CHECK(bank->records()[0].is_empty());
                CHECK_EQ(42, bank->records()[1].pixels[0]);
            }
        }
    }

    // A 256-wide record without a sane frame table is a wall.
    {
        const int desc = 26 + 20;
        Bytes bytes = header("wide", {{0, static_cast<std::uint32_t>(desc)}});
        descriptor(bytes, 256, 2, 28, 0, 1);
        for (int i = 0; i < 512; ++i) {
            bytes.u8(i < 4 ? 0 : i & 0xFF);  // first u32 = 0 < depth*4
        }
        const std::optional<TextureBank> bank =
            TextureBank::parse(ByteSpan{bytes.data()});
        CHECK(bank.has_value());
        if (bank && !bank->records().empty()) {
            const TextureRecord& record = bank->records()[0];
            CHECK_EQ(256, record.width);
            CHECK_EQ(2, record.height);
            CHECK_EQ(5, record.pixels[5]);
            CHECK_EQ(0, record.pixels[256]);
        }
    }

    // Rejects bad headers.
    {
        const std::vector<std::uint8_t> tiny(10, 0);
        CHECK(!TextureBank::parse(ByteSpan{tiny}).has_value());
        const std::vector<std::uint8_t> empty_count(100, 0);
        CHECK(!TextureBank::parse(ByteSpan{empty_count}).has_value());
        std::vector<std::uint8_t> many(100, 0);
        many[0] = 1;
        many[1] = 1;  // 257 records
        CHECK(!TextureBank::parse(ByteSpan{many}).has_value());
    }

    // Sparse rows under-run fails.
    {
        const std::vector<std::uint8_t> source = {0, 2, 1};
        CHECK(!TextureBank::decode_sparse_rows(ByteSpan{source}, 4, 1)
                   .has_value());
    }

    // The stacker: frames centre downwards, flat colours are left out.
    {
        const int desc = 26 + 20;
        Bytes bytes = header("anim", {{0, static_cast<std::uint32_t>(desc)}});
        descriptor(bytes, 2, 2, 28, 0, 2, 50);
        const int f0 = 8;
        const int f1 = f0 + 4 + 2 * 4;
        bytes.u32(static_cast<std::uint32_t>(f0))
            .u32(static_cast<std::uint32_t>(f1));
        bytes.u16(2).u16(2).u8(0).u8(0).u8(1).u8(2).u8(0).u8(0).u8(3).u8(4);
        bytes.u16(2).u16(2).u8(0).u8(0).u8(5).u8(6).u8(0).u8(0).u8(7).u8(8);

        const std::vector<std::uint8_t> file = bytes.data();
        const std::optional<TextureBank> bank = TextureBank::parse(ByteSpan{file});
        CHECK(bank.has_value());
        if (bank && !bank->records().empty()) {
            const skynet::formats::TextureStacked image =
                TextureStack::stacked(ByteSpan{file}, 0, bank->records()[0]);
            CHECK_EQ(2, image.width);
            CHECK_EQ(2, image.height);  // the frame box; frames are stacked in pixels
            CHECK_EQ(2, image.frames);
            CHECK(image.pixels ==
                  std::vector<std::uint8_t>({1, 2, 3, 4, 5, 6, 7, 8}));
        }

        const auto records = TextureStack::records(200, ByteSpan{file});
        CHECK_EQ(1u, records.size());
        if (!records.empty()) {
            CHECK_EQ(200, records[0].bank);
            CHECK_EQ(0, records[0].index);
            CHECK_EQ(2, records[0].frames);
            CHECK_EQ(50, records[0].ms_per_frame);
            CHECK(records[0].sprite);
            CHECK(!records[0].holes());
        }

        Bytes flat = header("Solid", {{5, 0}, {9, 0}});
        CHECK(TextureStack::records(0, ByteSpan{flat.data()}).empty());
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
