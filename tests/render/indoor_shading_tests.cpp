#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/map_file.h"
#include "formats/palette.h"
#include "world/lights/indoor_shading.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::HazeTable;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;
using skynet::IndoorShading;
using skynet::formats::Palette;
using retroeng::Vec3;

namespace {

/// A grey palette: index 0 black, index i (i, i, i), so a colour's luminance is
/// its index.
Palette grey_palette() {
    std::vector<std::uint8_t> rgba(768, 0);
    for (int i = 1; i < 256; ++i) {
        rgba[static_cast<std::size_t>(i) * 3] = static_cast<std::uint8_t>(i);
        rgba[static_cast<std::size_t>(i) * 3 + 1] =
            static_cast<std::uint8_t>(i);
        rgba[static_cast<std::size_t>(i) * 3 + 2] =
            static_cast<std::uint8_t>(i);
    }
    return Palette::parse(ByteSpan{rgba}).value();
}

/// A HAZE.000 whose row s scales every index by s/63: row 63 is the palette as
/// drawn, row 0 black.
HazeTable grey_haze() {
    std::vector<std::uint8_t> bytes(
        static_cast<std::size_t>(HazeTable::size), 0);
    for (int s = 0; s < HazeTable::steps; ++s) {
        for (int i = 0; i < 256; ++i) {
            bytes[static_cast<std::size_t>(s) * 256 +
                  static_cast<std::size_t>(i)] =
                static_cast<std::uint8_t>(i * s / (HazeTable::steps - 1));
        }
    }
    return *HazeTable::parse(ByteSpan{bytes});
}

/// A 2 x 1 map with no entities: the base MapFile::with builds on.
Bytes empty_map() {
    Bytes bytes;
    bytes.u32(0).u32(2).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.pad_to(MapFile::defaults_head_offset)
        .u32(0)
        .zeros(4)
        .u32(2);
    bytes.pad_to(MapFile::grid_offset).u32(0).u32(0);
    return bytes;
}

/// A variant-2 light at DOS (x, y, z).
MapEntity light_entity(int offset, int x, int y, int z, int intensity,
                       int enable) {
    MapEntity entity;
    entity.file_offset = offset;
    entity.flags = 2;
    entity.x = x;
    entity.y = y;
    entity.z = z;
    entity.light_intensity = intensity;
    entity.light_enable = enable;
    return entity;
}

}  // namespace

void indoor_shading_ambient_test() {
    const std::optional<MapFile> map = MapFile::parse(empty_map());
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const Palette palette = grey_palette();
    const HazeTable haze = grey_haze();
    const IndoorShading shading(*map, haze, palette);

    // The ambient is (0.62 + 0.62 + 0.68) / 3 = 0.64 of full brightness; the
    // rows rise by 1/63, so it lands on row 40.
    CHECK_EQ(0, shading.light_count());
    CHECK(std::abs(shading.ambient_level() - 40) <= 1);

    // Without lights every point is the ambient.
    CHECK_EQ(shading.ambient_level(),
             static_cast<int>(shading.vertex_shade(Vec3{100.0f, 200.0f, 300.0f},
                                                   Vec3::unit_y())));
    CHECK_EQ(shading.ambient_level(),
             static_cast<int>(shading.vertex_shade(
                 Vec3::zero(), Vec3{0.3f, -0.2f, 0.9f})));
}

void indoor_shading_light_test() {
    const std::optional<MapFile> base = MapFile::parse(empty_map());
    CHECK(base.has_value());
    if (!base) {
        return;
    }

    // Enable 100: range 10 x 100 = 1000 (inside the 400..6000 clamp);
    // intensity 140: energy 140 / 14 = 10, clamped to 3.5.
    const MapEntity light = light_entity(0x2000, 10, -20, 30, 140, 100);
    const MapFile map = base->with({light});
    const Palette palette = grey_palette();
    const HazeTable haze = grey_haze();
    const IndoorShading shading(map, haze, palette);

    CHECK_EQ(1, shading.light_count());
    // The light's world position is (x, -y, -z).
    const Vec3 at{10.0f, 20.0f, -30.0f};

    // Near it the vertex is brighter than the ambient; a zero normal faces
    // every light.
    const int near_light = shading.vertex_shade(at + Vec3{100.0f, 0.0f, 0.0f},
                                                Vec3::zero());
    CHECK(near_light > shading.ambient_level());

    // A normal facing the light and one facing away read the same (|N.L|).
    const Vec3 towards{1.0f, 0.0f, 0.0f};
    CHECK_EQ(static_cast<int>(
                 shading.vertex_shade(at + Vec3{100.0f, 0.0f, 0.0f}, towards)),
             near_light);

    // Past the range there is no light: the ambient alone.
    CHECK_EQ(shading.ambient_level(),
             static_cast<int>(shading.vertex_shade(
                 at + Vec3{2000.0f, 0.0f, 0.0f}, Vec3::zero())));

    // A light that does not start on is not gathered (enable 0, negative).
    const MapFile off = base->with({light_entity(0x2000, 0, 0, 0, 140, 0),
                                    light_entity(0x3000, 0, 0, 0, 140, -5)});
    const IndoorShading none(off, haze, palette);
    CHECK_EQ(0, none.light_count());
    CHECK_EQ(none.ambient_level(),
             static_cast<int>(none.vertex_shade(Vec3{1.0f, 2.0f, 3.0f},
                                                Vec3::zero())));

    // The range's lower clamp: enable 1 is 400 units, not 10.
    const MapFile small = base->with({light_entity(0x2000, 0, 0, 0, 100, 1)});
    const IndoorShading tight(small, haze, palette);
    CHECK_EQ(1, tight.light_count());
    CHECK(tight.vertex_shade(Vec3{100.0f, 0.0f, 0.0f}, Vec3::zero()) >
          tight.ambient_level());
    CHECK_EQ(tight.ambient_level(),
             static_cast<int>(tight.vertex_shade(Vec3{450.0f, 0.0f, 0.0f},
                                                 Vec3::zero())));
}

TEST_SUITE("indoor_shading") {

TEST_CASE("indoor_shading: indoor shading ambient test") {
    indoor_shading_ambient_test();
}

TEST_CASE("indoor_shading: indoor shading light test") {
    indoor_shading_light_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
