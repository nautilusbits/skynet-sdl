#include "support/test_support.h"

#include <string>
#include <vector>

#include "formats/bsa.h"

namespace skynet_tests {

using skynet::formats::BsaArchive;
using skynet::formats::BsaEntry;
using skynet::formats::BsaKey;
using skynet::formats::BsaVariant;
using skynet::formats::ByteSpan;

namespace {

void put_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

std::vector<std::uint8_t> toc(std::string_view name, std::uint8_t flags,
                              std::uint32_t size) {
    std::vector<std::uint8_t> entry(18, 0);
    for (std::size_t i = 0; i < name.size() && i < 13; ++i) {
        entry[i] = static_cast<std::uint8_t>(name[i]);
    }
    entry[13] = flags;
    entry[14] = static_cast<std::uint8_t>(size);
    entry[15] = static_cast<std::uint8_t>(size >> 8);
    entry[16] = static_cast<std::uint8_t>(size >> 16);
    entry[17] = static_cast<std::uint8_t>(size >> 24);
    return entry;
}

struct Item {
    std::string name;
    std::uint8_t flags;
    std::vector<std::uint8_t> data;
};

std::vector<std::uint8_t> archive(const std::vector<Item>& items) {
    std::vector<std::uint8_t> bytes;
    put_u16(bytes, static_cast<std::uint16_t>(items.size()));
    for (const Item& item : items) {
        bytes.insert(bytes.end(), item.data.begin(), item.data.end());
    }
    for (const Item& item : items) {
        const std::vector<std::uint8_t> entry =
            toc(item.name, item.flags, static_cast<std::uint32_t>(item.data.size()));
        bytes.insert(bytes.end(), entry.begin(), entry.end());
    }
    return bytes;
}

std::vector<std::uint8_t> ascii(std::string_view text) {
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

bool same(const std::vector<std::uint8_t>& a,
          const std::vector<std::uint8_t>& b) {
    return a == b;
}

}  // namespace

TEST_SUITE("bsa") {

TEST_CASE("bsa: all") {
    // Key derivation rejects bad passphrases.
    CHECK(BsaKey::derive("").empty());
    CHECK(BsaKey::derive("abcZ").empty());  // 'Z' is not a digit
    CHECK(BsaKey::derive("ab-c").empty());
    CHECK_EQ(21u, BsaKey::derive("kaJogANDrea").size());
    CHECK(BsaKey::of(BsaVariant::Installer).empty());

    // The key of one digit is its base-62 accumulation.
    {
        const std::vector<std::uint8_t> key = BsaKey::derive("b");
        // (62^28 - 1) / 61, little-endian base 256, clipped to 21 bytes.
        std::vector<std::uint8_t> number(64, 0);
        for (int r = 0; r < 28; ++r) {
            int carry = 1;
            for (std::size_t i = 0; i < number.size(); ++i) {
                const int v = number[i] * 62 + carry;
                number[i] = static_cast<std::uint8_t>(v);
                carry = v >> 8;
            }
        }
        std::vector<std::uint8_t> expected(number.begin(),
                                           number.begin() + 21);
        CHECK(same(expected, key));
    }

    // Reads plain and encrypted entries with running offsets.
    {
        const std::vector<std::uint8_t> plain =
            ascii("HELLO WORLD, THIS IS LONGER THAN TWENTY-ONE BYTES");
        const std::vector<std::uint8_t> key =
            BsaKey::of(BsaVariant::SkyNetFull);
        std::vector<std::uint8_t> encrypted(plain.size());
        for (std::size_t i = 0; i < plain.size(); ++i) {
            encrypted[i] =
                static_cast<std::uint8_t>(plain[i] + key[i % 21]);
        }

        TempFile file(archive({Item{"A.TXT", 0, {1, 2, 3}},
                               Item{"B.TXT", 1, encrypted}}));
        const auto archive_file =
            BsaArchive::open(file.path(), BsaVariant::SkyNetFull);
        CHECK_EQ(2u, archive_file->entries().size());
        CHECK_EQ(2, static_cast<int>(archive_file->entries()[0].offset));
        CHECK_EQ(5, static_cast<int>(archive_file->entries()[1].offset));

        const auto a = archive_file->read("a.txt");
        CHECK((a.has_value() && same(*a, {1, 2, 3})));
        const auto b = archive_file->read("B.TXT");
        CHECK((b.has_value() && same(*b, plain)));
        CHECK(!archive_file->read("C.TXT").has_value());
    }

    // Drops unsafe names and entries past the end but keeps offsets.
    {
        TempFile file(archive({Item{"../X", 0, {9}},
                               Item{"OK.BIN", 0, {7, 7}},
                               Item{"OK.BIN", 0, {8}}}));
        const auto a = BsaArchive::open(file.path(), BsaVariant::SkyNetFull);
        CHECK_EQ(1, a->dropped_entries());
        CHECK_EQ(2u, a->entries().size());
        CHECK_EQ(3, static_cast<int>(a->entries()[0].offset));
        const auto data = a->read("ok.bin");
        CHECK((data.has_value() && same(*data, {7, 7})));

        std::vector<std::uint8_t> big =
            archive({Item{"BIG.BIN", 0, {1, 2}}});
        // The TOC's size field is the last four bytes.
        big[big.size() - 4] = 0xFF;
        big[big.size() - 3] = 0xFF;
        big[big.size() - 2] = 0xFF;
        big[big.size() - 1] = 0xFF;
        TempFile bad(std::move(big));
        const auto b = BsaArchive::open(bad.path(), BsaVariant::SkyNetFull);
        CHECK(b->entries().empty());
        CHECK_EQ(1, b->dropped_entries());
    }

    // Name safety.
    {
        CHECK(BsaArchive::name_is_safe(ByteSpan{ascii("SKYNET.COL")}));
        CHECK(BsaArchive::name_is_safe(ByteSpan{ascii("T_1-2.X")}));
        CHECK(!BsaArchive::name_is_safe(ByteSpan{ascii(".HIDDEN")}));
        CHECK(!BsaArchive::name_is_safe(ByteSpan{ascii("-X")}));
        CHECK(!BsaArchive::name_is_safe(ByteSpan{ascii("A..B")}));
        CHECK(!BsaArchive::name_is_safe(ByteSpan{ascii("A.-B")}));
        CHECK(!BsaArchive::name_is_safe(ByteSpan{ascii("A/B")}));
        CHECK(!BsaArchive::name_is_safe(ByteSpan{}));
    }

    // Bad headers throw.
    {
        TempFile one({0});
        CHECK_THROWS(BsaArchive::open(one.path(), BsaVariant::SkyNetFull));
        TempFile zero({0, 0, 0, 0});
        CHECK_THROWS(BsaArchive::open(zero.path(), BsaVariant::SkyNetFull));
        TempFile five({5, 0, 0, 0});
        CHECK_THROWS(BsaArchive::open(five.path(), BsaVariant::SkyNetFull));
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
