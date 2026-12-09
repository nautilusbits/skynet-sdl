#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/map_file.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;

namespace {

/// A 2 x 1 grid map; the body is appended after the grid at 0x2544.
Bytes header(std::uint32_t cell0, std::uint32_t cell1,
             std::uint32_t outdoor = 2, int defaults_head = 0) {
    Bytes bytes;
    bytes.u32(0).u32(2).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.ascii("WALL").zeros(4);                  // slot 0
    bytes.ascii("PC").u8(0).ascii("ZZYYX");        // slot 1: stale bytes after the NUL
    bytes.ascii("XXXXXXXX");                       // slot 2: past the table, but looks like text
    bytes.ascii(" junk..").u8(0);                  // slot 3: not a name
    bytes.pad_to(MapFile::defaults_head_offset)
        .u32(static_cast<std::uint32_t>(defaults_head))
        .zeros(4)
        .u32(outdoor);
    bytes.pad_to(MapFile::grid_offset).u32(cell0).u32(cell1);
    return bytes;
}

Bytes& head(Bytes& bytes, std::uint32_t next, int x, int y, int z,
            int flags) {
    const auto sub = static_cast<std::uint32_t>(
        static_cast<int>(bytes.size()) + MapFile::head_length);
    return bytes.u32(next)
        .u32(0)
        .u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z))
        .u8(flags)
        .u32(sub);
}

bool close(double expected, double actual) {
    return std::abs(expected - actual) < 1e-9;
}

void walk_test() {
    constexpr int e1 = 0x2544;  // variant 1, 48 bytes
    constexpr int e2 = e1 + 48; // variant 2, 35 bytes
    constexpr int link = e2 + 35;  // 10-byte link record
    constexpr int def = link + 10; // 13-byte defaults node
    constexpr int e3 = def + 13;   // variant 1 without a link: takes the default
    constexpr int skip = e3 + 48;  // flag 0x08, skipped
    constexpr int e4 = skip + 36;  // the last block, a 36-byte marker heading cell 1

    Bytes bytes = header(static_cast<std::uint32_t>(e1),
                         static_cast<std::uint32_t>(skip), 1, def);
    head(bytes, static_cast<std::uint32_t>(e2), 100, -200, 300, 1)
        .u32(0x800 + 512)
        .u32(1024)
        .u32(0x7FF)
        .u16(1)
        .u16(40)
        .u16(0xBEEF)
        .u8(6)
        .u32(static_cast<std::uint32_t>(link));
    head(bytes, static_cast<std::uint32_t>(e3), 5, 6, 7, 2)
        .u16(300)
        .u8(1)
        .u8(0x5F)
        .u32(static_cast<std::uint32_t>(e1))
        .u16(120);
    bytes.u8(3).u16(-50).u16(0).u32(static_cast<std::uint32_t>(e2)).u8(0xF1);
    bytes.u32(0).u16(0).u32(static_cast<std::uint32_t>(link)).u16(77).u8(4);
    head(bytes, 0xFFFFFFFE, 8, 9, 10, 1)
        .zeros(12)
        .u16(0)
        .u16(0)
        .u16(0)
        .u8(0)
        .u32(0xFFFFFFFE);
    head(bytes, static_cast<std::uint32_t>(e4), 0, 0, 0, 0x08 | 3).zeros(11);
    head(bytes, 0, 11, 12, 13, 3)
        .u16(299 * 128 + 2)
        .u16(25)
        .u8(9)
        .u8(0)
        .u32(0)
        .u8(0x80 | 46);
    CHECK_EQ(static_cast<std::size_t>(e4 + 36), bytes.size());

    const std::optional<MapFile> file = MapFile::parse(ByteSpan{bytes.data()});
    CHECK(file.has_value());
    if (!file) {
        return;
    }
    CHECK(file->is_outdoor());
    CHECK_EQ(2, file->grid_width());
    CHECK_EQ(1, file->grid_height());
    CHECK_EQ(4u, file->entities().size());
    CHECK(file->skipped_offsets() == std::vector<int>({skip}));
    CHECK(file->names() == std::vector<std::string>({"WALL", "PC"}));

    if (file->entities().size() != 4) {
        return;
    }

    const MapEntity& a = file->entities()[0];
    CHECK(a.variant() == MapEntityVariant::Mesh);
    CHECK_EQ(100, a.x);
    CHECK_EQ(-200, a.y);
    CHECK_EQ(300, a.z);
    CHECK(close(3.14159265358979323846 / 2.0, a.pitch_radians()));
    CHECK(close(3.14159265358979323846, a.yaw_radians()));
    CHECK_EQ(std::string("PC"), file->entity_name(a));
    CHECK_EQ(40, a.hit_points);
    CHECK_EQ(0xBEEF, a.sub10);
    CHECK_EQ(6, a.state_byte);
    CHECK_EQ(link, a.link_offset);
    CHECK(!a.uses_defaults);
    CHECK(a.link.has_value());
    if (a.link) {
        CHECK_EQ(link, a.link->offset);
        CHECK_EQ(3, a.link->destroy_type);
        CHECK_EQ(-50, a.link->destroy_param);
        CHECK_EQ(0, a.link->unknown3);
        CHECK_EQ(e2, a.link->next);
        CHECK_EQ(0xF1, a.link->act_type);
    }
    CHECK_EQ(0xF1, a.act_type);
    CHECK_EQ(e2, a.link_next);
    CHECK_EQ(48u, a.block.size());
    CHECK_EQ(23u, a.sub_record.size());

    const MapEntity& light = file->entities()[1];
    CHECK(light.variant() == MapEntityVariant::Light);
    CHECK_EQ(300, light.light_intensity);
    CHECK_EQ(120, light.light_enable);
    CHECK_EQ(1, light.state_byte);
    CHECK_EQ(0x5F, light.act_type);
    CHECK_EQ(e1, light.link_next);

    const MapEntity& d = file->entities()[2];
    CHECK(d.uses_defaults);
    CHECK_EQ(77, d.hit_points);
    CHECK_EQ(4, d.state_byte);
    CHECK_EQ(link, d.link_offset);
    CHECK_EQ(-2, d.own_link_offset);
    CHECK_EQ(std::string("WALL"), file->entity_name(d));

    const MapEntity& marker = file->entities()[3];
    CHECK_EQ(1, marker.cell_x);
    CHECK_EQ(0, marker.cell_z);
    CHECK(marker.is_marker());
    CHECK_EQ(2, marker.marker_type);
    CHECK_EQ(46, marker.enemy_type);
    CHECK(marker.convoy);
    CHECK_EQ(25, marker.param16);
    CHECK_EQ(9, marker.param8);

    CHECK(file->try_get_entity_at(e2) == &light);
}

void cycle_test() {
    constexpr int a = 0x2544;
    constexpr int b = a + 36;
    Bytes bytes = header(a, 0);
    head(bytes, static_cast<std::uint32_t>(b), 1, 0, 0, 3).zeros(11);
    head(bytes, static_cast<std::uint32_t>(a), 2, 0, 0, 3).zeros(11);

    const std::optional<MapFile> file = MapFile::parse(ByteSpan{bytes.data()});
    CHECK(file.has_value());
    if (file) {
        CHECK_EQ(2u, file->entities().size());
        CHECK(file->names().empty());
    }
}

void header_tests() {
    const std::vector<std::uint8_t> tiny(100, 0);
    CHECK(!MapFile::parse(ByteSpan{tiny}).has_value());

    Bytes ok = header(0, 0);
    const std::vector<std::uint8_t> good = ok.data();
    CHECK(MapFile::parse(ByteSpan{good}).has_value());

    std::vector<std::uint8_t> bad = good;
    bad[16] = 0;
    CHECK(!MapFile::parse(ByteSpan{bad}).has_value());

    // Grid cut off.
    CHECK(!MapFile::parse(ByteSpan{good.data(), good.size() - 1}).has_value());
}

void slot_name_tests() {
    const auto slot = [](const std::string& text) {
        return MapFile::slot_name(ByteSpan{
            reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    };
    CHECK_EQ(std::string("PC"), slot(std::string("PC\0ZZYYX", 8)));
    CHECK_EQ(std::string("TREE01"), slot(std::string("TREE01\0\0", 8)));
    CHECK_EQ(std::string("A_B-C.D"), slot(std::string("A_B-C.D\0", 8)));
    CHECK_EQ(std::string(""), slot(std::string("_ABC\0\0\0\0", 8)));
    CHECK_EQ(std::string(""), slot(std::string("AB C\0\0\0\0", 8)));
    CHECK_EQ(std::string("ABCDEFGH"), slot(std::string("ABCDEFGH", 8)));
}

void block_length_tests() {
    CHECK_EQ(36, MapFile::block_length(0));
    CHECK_EQ(48, MapFile::block_length(1));
    CHECK_EQ(35, MapFile::block_length(2));
    CHECK_EQ(36, MapFile::block_length(3));
}

}  // namespace

TEST_SUITE("map_file") {

TEST_CASE("map_file: walk test") {
    walk_test();
}

TEST_CASE("map_file: cycle test") {
    cycle_test();
}

TEST_CASE("map_file: header tests") {
    header_tests();
}

TEST_CASE("map_file: slot name tests") {
    slot_name_tests();
}

TEST_CASE("map_file: block length tests") {
    block_length_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
