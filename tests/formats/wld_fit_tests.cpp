#include "support/test_support.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/map_file.h"
#include "formats/wld_fit.h"
#include "formats/wld_file.h"
#include "formats/wld_terrain.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::MapFile;
using skynet::formats::WldCandidate;
using skynet::formats::WldFile;
using skynet::formats::WldFit;
using skynet::formats::WldFitResult;
using skynet::formats::WldTerrain;

namespace {

/// A 2 x 1 grid map whose first entity starts at 0x2544.
Bytes map_header(std::uint32_t cell0) {
    Bytes bytes;
    bytes.u32(0).u32(2).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.zeros(40);
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(0);
    bytes.pad_to(MapFile::grid_offset).u32(cell0).u32(0);
    return bytes;
}

Bytes& head(Bytes& bytes, std::uint32_t next, int x, int y, int z, int flags) {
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

/// A 36-byte variant-3 marker, sprite bank 299 (marker type 1).
void marker(Bytes& bytes, std::uint32_t next, int x, int y, int z) {
    head(bytes, next, x, y, z, 3)
        .u16(299 * 128 + 1)
        .u16(0)
        .u8(0)
        .u8(0)
        .u32(0)
        .u8(0);
}

/// A 48-byte variant-1 mesh with no link record.
void mesh(Bytes& bytes, std::uint32_t next, int x, int y, int z) {
    head(bytes, next, x, y, z, 1)
        .u32(0)
        .u32(0)
        .u32(0)
        .u16(0)
        .u16(0)
        .u16(0)
        .u8(0)
        .u32(0);
}

std::vector<std::uint8_t> marker_map(int count, int x, int y, int z) {
    Bytes bytes = map_header(0x2544);
    for (int i = 0; i < count; ++i) {
        const auto next = static_cast<std::uint32_t>(
            i + 1 < count ? static_cast<int>(bytes.size()) + 36 : 0);
        marker(bytes, next, x + i, y, z + i);
    }
    return bytes.data();
}

std::optional<WldTerrain> flat_terrain(std::vector<std::uint8_t>& bytes) {
    WldFile file = WldFile::create();
    bytes = file.write();
    return WldTerrain::parse(ByteSpan{bytes}, false);
}

void ground_point_tests() {
    // Markers contribute their foot, y + 16.
    {
        const std::vector<std::uint8_t> bytes = marker_map(8, 10, -40, 20);
        const std::optional<MapFile> map = MapFile::parse(ByteSpan{bytes});
        CHECK(map.has_value());
        if (map) {
            const auto points = WldFit::ground_points(*map);
            CHECK_EQ(8u, points.size());
            if (points.size() == 8) {
                CHECK_EQ(10.0, points[0].x);
                CHECK_EQ(24.0, points[0].up);
                CHECK_EQ(20.0, points[0].z);
            }
        }
    }

    // With fewer than 8 markers, meshes at -y are added.
    {
        Bytes bytes = map_header(0x2544);
        for (int i = 0; i < 2; ++i) {
            marker(bytes,
                   static_cast<std::uint32_t>(static_cast<int>(bytes.size()) + 36),
                   0, -16, 0);
        }
        for (int i = 0; i < 6; ++i) {
            mesh(bytes,
                 static_cast<std::uint32_t>(
                     i + 1 < 6 ? static_cast<int>(bytes.size()) + 48 : 0),
                 0, -30, 0);
        }
        const std::optional<MapFile> map =
            MapFile::parse(ByteSpan{bytes.data()});
        CHECK(map.has_value());
        if (map) {
            const auto points = WldFit::ground_points(*map);
            CHECK_EQ(8u, points.size());
            if (points.size() == 8) {
                CHECK_EQ(0.0, points[0].up);
                CHECK_EQ(30.0, points[6].up);
            }
        }
    }
}

void fit_tests() {
    std::vector<std::uint8_t> terrain_bytes;
    const std::optional<WldTerrain> terrain = flat_terrain(terrain_bytes);
    CHECK(terrain.has_value());
    if (!terrain) {
        return;
    }

    // Eight markers on the flat ground: the best candidate wins.
    {
        const std::vector<std::uint8_t> map_bytes = marker_map(8, 10, -40, 20);
        const std::optional<MapFile> map = MapFile::parse(ByteSpan{map_bytes});
        CHECK(map.has_value());
        if (map) {
            const std::vector<WldCandidate> candidates = {
                {"030", &*terrain}};
            const std::optional<WldFitResult> fit =
                WldFit::best_fit(*map, candidates);
            CHECK(fit.has_value());
            if (fit) {
                CHECK_EQ(std::string("030"), fit->suffix);
                CHECK_EQ(8, fit->on_ground);
                CHECK_EQ(8, fit->points);
            }
        }
    }

    // A tie goes to the first candidate.
    {
        const std::vector<std::uint8_t> map_bytes = marker_map(8, 0, -40, 0);
        const std::optional<MapFile> map = MapFile::parse(ByteSpan{map_bytes});
        CHECK(map.has_value());
        if (map) {
            const std::vector<WldCandidate> candidates = {
                {"001", &*terrain}, {"030", &*terrain}};
            const std::optional<WldFitResult> fit =
                WldFit::best_fit(*map, candidates);
            CHECK(fit.has_value());
            if (fit) {
                CHECK_EQ(std::string("001"), fit->suffix);
            }
        }
    }

    // Fewer than 8 points: no fit.
    {
        const std::vector<std::uint8_t> map_bytes = marker_map(7, 0, -40, 0);
        const std::optional<MapFile> map = MapFile::parse(ByteSpan{map_bytes});
        CHECK(map.has_value());
        if (map) {
            CHECK(!WldFit::best_fit(*map, {{"030", &*terrain}}).has_value());
        }
    }

    // Points far above the ground: no candidate reaches the share.
    {
        const std::vector<std::uint8_t> map_bytes =
            marker_map(8, 0, -1000, 0);
        const std::optional<MapFile> map = MapFile::parse(ByteSpan{map_bytes});
        CHECK(map.has_value());
        if (map) {
            CHECK(!WldFit::best_fit(*map, {{"030", &*terrain}}).has_value());
        }
    }
}

}  // namespace

TEST_SUITE("wld_fit") {

TEST_CASE("wld_fit: ground point tests") {
    ground_point_tests();
}

TEST_CASE("wld_fit: fit tests") {
    fit_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
