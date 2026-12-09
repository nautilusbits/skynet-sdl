#include "support/test_support.h"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/hmi_file.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::HmiEvent;
using skynet::formats::HmiFile;

namespace {

/// A song with one track per stream; table at 0xF0, tracks back to back from
/// 0x100, each stream at track + 0x60.
std::vector<std::uint8_t> song(
    const std::vector<std::vector<std::uint8_t>>& streams) {
    Bytes b;
    b.ascii(HmiFile::magic)
        .pad_to(0xD2)
        .u16(480)
        .u16(120)
        .pad_to(0xE4)
        .u16(static_cast<int>(streams.size()))
        .u16(0)
        .u32(0xF0)
        .pad_to(0xF0);

    int offset = 0x100;
    std::vector<int> offsets;
    for (const auto& stream : streams) {
        offsets.push_back(offset);
        offset += 0x60 + static_cast<int>(stream.size());
    }
    for (int o : offsets) {
        b.u32(static_cast<std::uint32_t>(o));
    }
    b.pad_to(0x100);

    for (const auto& stream : streams) {
        const int start = static_cast<int>(b.size());
        b.ascii(HmiFile::track_magic)
            .pad_to(static_cast<std::size_t>(start + 0x57))
            .u32(0x60)
            .pad_to(static_cast<std::size_t>(start + 0x60))
            .raw(stream.data(), stream.size());
    }
    return b.data();
}

std::vector<std::uint8_t> bytes_of(std::initializer_list<int> values) {
    std::vector<std::uint8_t> out;
    out.reserve(values.size());
    for (int value : values) {
        out.push_back(static_cast<std::uint8_t>(value));
    }
    return out;
}

void header_and_note_on_durations_become_note_offs() {
    // Note on ch 1 (60, vel 100, dur 0x81 0x00 = 128); +10 program 5; a new
    // note with velocity 0 = an immediate off; end of track.
    const std::optional<HmiFile> parsed = HmiFile::parse(song({bytes_of(
        {0x00, 0x91, 60, 100, 0x81, 0x00, 0x0A, 0xC1, 5, 0x00, 0x91, 61, 0,
         0, 0x00, 0xFF, 0x2F, 0})}));
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK_EQ(480, parsed->division());
    CHECK_EQ(120, parsed->rate());
    CHECK_EQ(10, parsed->length());
    CHECK_EQ((std::vector<int>{128, 0}), parsed->note_durations());
    CHECK_EQ((std::vector<HmiEvent>{{0, 0x90, 1, 60, 100},
                                    {10, 0xC0, 1, 5, 0},
                                    {10, 0x80, 1, 61, 0},
                                    {128, 0x80, 1, 60, 0}}),
             parsed->events());
    CHECK_EQ(1u, parsed->tracks().size());
    if (!parsed->tracks().empty()) {
        CHECK_EQ(std::string("end of track"), parsed->tracks()[0].end);
    }
}

void private_fe_events_skip_their_fixed_lengths() {
    // FE 10: FE, sub, 2 bytes, then byte[4] (= 1) + 5 more counting byte[4];
    // FE 13: 12 bytes in all; then a bend and a tempo.
    const std::vector<std::uint8_t> stream = bytes_of(
        {0x00, 0xFE, 0x10, 0, 0, 1, 9, 9, 9, 9, 9,
         0x00, 0xFE, 0x13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
         0x05, 0xE2, 0x7F, 0x7F, 0x00, 0xFF, 0x51, 3, 0x07, 0xA1, 0x20, 0x00,
         0xFF, 0x2F, 0});
    const std::optional<HmiFile> parsed = HmiFile::parse(song({stream}));
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const std::map<int, int>& fe = parsed->private_events();
    CHECK_EQ(1, fe.at(0x10));
    CHECK_EQ(1, fe.at(0x13));
    CHECK_EQ((std::vector<HmiEvent>{{5, 0xE0, 2, 16383, 0},
                                    {5, 0x51, 0, 500000, 0}}),
             parsed->events());
}

void track_ends_where_the_next_begins_and_duplicates_parse_once() {
    std::vector<std::uint8_t> bytes = song(
        {bytes_of({0x00, 0x90, 40, 1, 0x02}), bytes_of({0x03, 0xB0, 7, 100})});
    const std::optional<HmiFile> parsed = HmiFile::parse(ByteSpan{bytes});
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK_EQ(2u, parsed->tracks().size());
    CHECK_EQ(std::string("ran off the end"), parsed->tracks()[0].end);
    CHECK_EQ((std::vector<HmiEvent>{{0, 0x90, 0, 40, 1},
                                    {2, 0x80, 0, 40, 0},
                                    {3, 0xB0, 0, 7, 100}}),
             parsed->events());

    // Second table entry = the first track.
    bytes[0xF4] = bytes[0xF0];
    bytes[0xF5] = bytes[0xF1];
    const std::optional<HmiFile> duplicate = HmiFile::parse(ByteSpan{bytes});
    CHECK(duplicate.has_value());
    if (duplicate) {
        CHECK_EQ(1u, duplicate->tracks().size());
    }
}

void corrupt_varlen_and_bad_header_are_handled() {
    const std::optional<HmiFile> parsed = HmiFile::parse(
        song({bytes_of({0xFF, 0xFF, 0xFF, 0xFF, 0x7F})}));
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK_EQ(std::string("corrupt delta time"), parsed->tracks()[0].end);
    }

    const std::vector<std::uint8_t> zeros(0x100, 0);
    CHECK(!HmiFile::parse(ByteSpan{zeros}).has_value());

    std::vector<std::uint8_t> bad = song({bytes_of({0x00, 0xFF, 0x2F, 0})});
    bad[0xE4] = 0;
    CHECK(!HmiFile::parse(ByteSpan{bad}).has_value());
}

}  // namespace

TEST_SUITE("hmi_file") {

TEST_CASE("hmi_file: header and note on durations become note offs") {
    header_and_note_on_durations_become_note_offs();
}

TEST_CASE("hmi_file: private fe events skip their fixed lengths") {
    private_fe_events_skip_their_fixed_lengths();
}

TEST_CASE("hmi_file: track ends where the next begins and duplicates parse once") {
    track_ends_where_the_next_begins_and_duplicates_parse_once();
}

TEST_CASE("hmi_file: corrupt varlen and bad header are handled") {
    corrupt_varlen_and_bad_header_are_handled();
}

}  // TEST_SUITE

}  // namespace skynet_tests
