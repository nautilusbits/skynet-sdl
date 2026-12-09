#include "support/test_support.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/math.h"
#include "retroeng/core/sim_random.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/palette.h"
#include "world/water/water_breath.h"
#include "world/water/water_level.h"
#include "world/water/water_look.h"

namespace skynet_tests {

using retroeng::SimRandom;
using retroeng::Vec4;
using skynet::formats::ByteSpan;
using skynet::formats::GameData;
using skynet::formats::MapFile;
using skynet::formats::Palette;
using skynet::water::BreathFrame;
using skynet::water::Rgb;
using skynet::water::WaterBreath;
using skynet::water::WaterLevel;
using skynet::water::WaterLook;

namespace {

/// A throw-away folder under the system temp directory, removed when the test
/// ends.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const std::string base =
            std::filesystem::temp_directory_path().u8string();
        char suffix[128];
        std::snprintf(suffix, sizeof(suffix), "skynet-water-tests-%d-%d",
                      static_cast<int>(std::random_device{}() & 0x7fffffff),
                      counter.fetch_add(1));
        path_ = retroeng::path_join(base, suffix);
        retroeng::create_directories(path_);
    }

    ~TempDir() {
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::u8path(path_), error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::string& path() const { return path_; }

private:
    std::string path_;
};

void write_file(const std::string& dir, std::string_view name,
                const Bytes& bytes) {
    retroeng::FileWriter writer(retroeng::path_join(dir, std::string(name)));
    if (bytes.size() > 0) {
        writer.write(bytes.data().data(), bytes.size());
    }
    writer.close();
}

bool near(float expected, float actual, float tolerance = 1e-4f) {
    return std::fabs(expected - actual) <= tolerance;
}

// ---- maps ----------------------------------------------------------------

/// A 2 x 1 grid map; the body is appended after the grid at 0x2544.
Bytes map_header(std::uint32_t cell0, std::uint32_t cell1) {
    Bytes bytes;
    bytes.u32(0).u32(2).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(2);
    bytes.pad_to(MapFile::grid_offset).u32(cell0).u32(cell1);
    return bytes;
}

/// A 36-byte variant-3 block: `sprite_index` encodes bank and record.
Bytes& sprite_entity(Bytes& bytes, std::uint32_t next, int x, int y, int z,
                     int sprite_index) {
    const auto sub = static_cast<std::uint32_t>(
        static_cast<int>(bytes.size()) + MapFile::head_length);
    return bytes.u32(next)
        .u32(0)
        .u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z))
        .u8(3)
        .u32(sub)
        .u16(sprite_index)
        .u16(0)
        .u8(0)
        .u8(0)
        .u32(0)
        .u8(0);
}

int marker_sprite(int type) {
    return MapFile::marker_bank * 128 + type;
}

/// A map whose first cell holds `first` and second `second` (marker types).
Bytes marker_map(int first, int second) {
    constexpr int e1 = 0x2544;
    constexpr int e2 = e1 + 36;
    Bytes bytes = map_header(e1, e2);
    sprite_entity(bytes, 0, 1, -100, 2, marker_sprite(first));
    sprite_entity(bytes, 0, 3, -300, 4, marker_sprite(second));
    return bytes;
}

std::optional<MapFile> parse_map(const Bytes& bytes) {
    return MapFile::parse(ByteSpan{bytes.data()});
}

// ---- palettes and haze ---------------------------------------------------

/// A grey palette: index i is (i, i, i), parsed.
std::optional<Palette> grey_palette() {
    Bytes bytes;
    for (int i = 0; i < Palette::colors; ++i) {
        bytes.u8(i).u8(i).u8(i);
    }
    return Palette::parse(ByteSpan{bytes.data()});
}

/// A 64 x 256 HAZE table, identity except `special_row`, which either halves
/// every index (mode 0) or shifts it by one (mode 1).
Bytes haze_table(int special_row, int mode) {
    Bytes bytes;
    for (int row = 0; row < 64; ++row) {
        for (int i = 0; i < Palette::colors; ++i) {
            int value = i;
            if (row == special_row) {
                value = mode == 0 ? i / 2 : (i + 1) % Palette::colors;
            }
            bytes.u8(value);
        }
    }
    return bytes;
}

/// SKYNTWTR.COL: each entry is half its SKYNET.COL colour plus (35, 35, 126).
Bytes underwater_palette() {
    Bytes bytes;
    for (int i = 0; i < Palette::colors; ++i) {
        bytes.u8(i / 2 + 35).u8(i / 2 + 35).u8(std::min(252, i / 2 + 126));
    }
    return bytes;
}

// ---- WaterLevel ----------------------------------------------------------

void water_level_clear_test() {
    const auto map = parse_map(marker_map(WaterLevel::marker_murky,
                                          WaterLevel::marker_clear));
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const auto water = WaterLevel::find(*map);
    CHECK(water.has_value());
    if (!water) {
        return;
    }

    CHECK_EQ(WaterLevel::marker_clear, water->marker());
    // The 103 marker sits at y = -300; the surface is 16 above it.
    CHECK(near(316.0f, water->surface()));
    CHECK(near(316.0f, water->target()));
    CHECK(near(16.0f, water->glide()));
    CHECK_EQ(std::string("HAZE.005"),
             std::string(water->haze_file()));
    CHECK_EQ(8, water->haze_row());
}

void water_level_murky_test() {
    // 103 is absent, so the 104 marker wins.
    const auto map = parse_map(marker_map(WaterLevel::marker_murky,
                                          WaterLevel::marker_murky));
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const auto water = WaterLevel::find(*map);
    CHECK(water.has_value());
    if (!water) {
        return;
    }

    CHECK_EQ(WaterLevel::marker_murky, water->marker());
    CHECK(near(116.0f, water->surface()));
    CHECK(near(8.0f, water->glide()));
    CHECK_EQ(std::string("HAZE.006"),
             std::string(water->haze_file()));
    CHECK_EQ(3, water->haze_row());
}

void water_level_dry_test() {
    constexpr int e1 = 0x2544;
    constexpr int e2 = e1 + 36;
    Bytes bytes = map_header(e1, e2);
    sprite_entity(bytes, 0, 0, 0, 0, 10 * 128 + 5);       // an ordinary sprite
    sprite_entity(bytes, 0, 0, 0, 0, marker_sprite(105));  // not a water marker
    const auto map = parse_map(bytes);
    CHECK(map.has_value());
    if (map) {
        CHECK(!WaterLevel::find(*map).has_value());
    }
}

void water_level_glide_test() {
    WaterLevel clear{WaterLevel::marker_clear, 0.0f};
    clear.move(100.0f, false);
    clear.tick(1.0f);
    CHECK(near(16.0f, clear.surface()));
    clear.tick(10.0f);
    CHECK(near(100.0f, clear.surface()));

    clear.move(-200.0f, false);
    clear.tick(1.0f);
    CHECK(near(84.0f, clear.surface()));
    clear.move(-50.0f, true);
    CHECK(near(-50.0f, clear.target()));
    clear.tick(4.0f);
    CHECK(near(20.0f, clear.surface()));
    clear.tick(100.0f);
    CHECK(near(-50.0f, clear.surface()));

    // Saved state, and the murky glide.
    WaterLevel murky{WaterLevel::marker_murky, 0.0f};
    murky.set(5.0f, 5.0f);
    murky.move(20.0f, false);
    murky.tick(1.0f);
    CHECK(near(13.0f, murky.surface()));
    CHECK(near(8.0f, murky.glide()));
    murky.tick(10.0f);
    CHECK(near(25.0f, murky.surface()));
}

// ---- WaterLook -----------------------------------------------------------

void water_look_fit_test() {
    const auto grey = grey_palette();
    CHECK(grey.has_value());
    if (!grey) {
        return;
    }
    const Palette& palette = *grey;

    // A remap that changes nothing does not blend.
    CHECK(!WaterLook::fit(palette, [&palette](int i) {
        return Rgb{palette.r(i), palette.g(i), palette.b(i)};
    }).has_value());

    // Halving the palette: alpha 0.5, colour almost zero.
    const auto half = WaterLook::fit(palette, [&palette](int i) {
        return Rgb{static_cast<std::uint8_t>(palette.r(i) / 2),
                   static_cast<std::uint8_t>(palette.g(i) / 2),
                   static_cast<std::uint8_t>(palette.b(i) / 2)};
    });
    CHECK(half.has_value());
    if (half) {
        CHECK(near(0.5f, half->w, 2e-3f));
        CHECK(half->x < 0.01f);
        CHECK(half->y < 0.01f);
        CHECK(half->z < 0.01f);
    }

    // A constant target: alpha 1 and that colour.
    const auto constant = WaterLook::fit(palette, [](int) {
        return Rgb{25, 50, 75};
    });
    CHECK(constant.has_value());
    if (constant) {
        CHECK(near(1.0f, constant->w));
        CHECK(near(25.0f / 255.0f, constant->x));
        CHECK(near(50.0f / 255.0f, constant->y));
        CHECK(near(75.0f / 255.0f, constant->z));
    }

    // A target outside 0..100 doubled: the slope is 2, so it brightens and is
    // rejected.
    Bytes small;
    for (int i = 0; i < Palette::colors; ++i) {
        const int v = i % 101;
        small.u8(v).u8(v).u8(v);
    }
    const auto small_palette = Palette::parse(ByteSpan{small.data()});
    CHECK(small_palette.has_value());
    if (small_palette) {
        CHECK(!WaterLook::fit(*small_palette, [&small_palette](int i) {
            const int v = small_palette->r(i);
            return Rgb{static_cast<std::uint8_t>(v * 2),
                       static_cast<std::uint8_t>(v * 2),
                       static_cast<std::uint8_t>(v * 2)};
        }).has_value());
    }

    // A palette of one colour gives no slope: identity, so no blend.
    Bytes flat;
    for (int i = 0; i < Palette::colors; ++i) {
        flat.u8(40).u8(40).u8(40);
    }
    const auto flat_palette = Palette::parse(ByteSpan{flat.data()});
    CHECK(flat_palette.has_value());
    if (flat_palette) {
        CHECK(!WaterLook::fit(*flat_palette, [](int) {
            return Rgb{10, 20, 30};
        }).has_value());
    }
}

void water_look_load_test() {
    TempDir dir;
    write_file(dir.path(), "MDMDMAP2.BSA", Bytes{});
    write_file(dir.path(), "HAZE.005", haze_table(8, 0));
    write_file(dir.path(), "HAZE.006", haze_table(3, 1));
    write_file(dir.path(), "SKYNTWTR.COL", underwater_palette());

    const auto data = GameData::open(dir.path());
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const auto palette = grey_palette();
    CHECK(palette.has_value());
    if (!palette) {
        return;
    }

    const WaterLevel clear{WaterLevel::marker_clear, 0.0f};
    const WaterLook look = WaterLook::load(*data, *palette, clear);
    CHECK(look.remap.has_value());
    if (look.remap) {
        CHECK_EQ(static_cast<std::size_t>(256), look.remap->size());
        CHECK_EQ(3, (*look.remap)[7]);
        CHECK_EQ(127, (*look.remap)[255]);
    }
    // HAZE.005 row 8 halves the palette: alpha 0.5, a trace of colour.
    CHECK(near(0.5f, look.surface.w, 2e-3f));
    CHECK(look.surface.x < 0.01f);
    // SKYNTWTR.COL: 0.5*c + (35, 35, 126).
    CHECK(near(0.5f, look.underwater.w, 2e-3f));
    CHECK(near(35.0f / 127.5f, look.underwater.x, 4e-3f));
    CHECK(near(35.0f / 127.5f, look.underwater.y, 4e-3f));
    CHECK(look.underwater.z > 0.97f);
    CHECK(look.underwater.z <= 1.0f);

    // The murky level reads HAZE.006 row 3.
    const WaterLevel murky{WaterLevel::marker_murky, 0.0f};
    const WaterLook murky_look = WaterLook::load(*data, *palette, murky);
    CHECK(murky_look.remap.has_value());
    if (murky_look.remap) {
        CHECK_EQ(1, (*murky_look.remap)[0]);
        CHECK_EQ(0, (*murky_look.remap)[255]);
    }
}

void water_look_missing_test() {
    TempDir dir;
    write_file(dir.path(), "MDMDMAP2.BSA", Bytes{});

    const auto data = GameData::open(dir.path());
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const auto palette = grey_palette();
    CHECK(palette.has_value());
    if (!palette) {
        return;
    }

    const WaterLevel clear{WaterLevel::marker_clear, 0.0f};
    const WaterLook look = WaterLook::load(*data, *palette, clear);
    CHECK(!look.remap.has_value());
    CHECK_EQ(WaterLook::default_surface, look.surface);
    CHECK_EQ(WaterLook::default_underwater, look.underwater);
}

// ---- WaterBreath ---------------------------------------------------------

void water_breath_constants_test() {
    CHECK_EQ(0x73, WaterBreath::splash_sound);
    CHECK_EQ(0x74, WaterBreath::drown_sound);
    CHECK_EQ(0x76, WaterBreath::bubbles_sound);
    CHECK_EQ(0x7a, WaterBreath::get_air_sound);
    CHECK(near(12.0f, WaterBreath::air_seconds));
    CHECK(near(0.5f, WaterBreath::gasp_seconds));
    CHECK(near(85.0f, WaterBreath::drown_per_second));
    CHECK(near(16.0f, WaterBreath::under_speed_divisor));
}

void water_breath_transitions_test() {
    WaterBreath breath;
    CHECK(!breath.is_under());
    CHECK(near(0.0f, breath.under()));

    BreathFrame frame = breath.tick(0.5f, false);
    CHECK(!frame.went_under);
    CHECK(!frame.came_up);
    CHECK(near(0.0f, frame.damage));

    frame = breath.tick(0.016f, true);
    CHECK(frame.went_under);
    CHECK(!frame.came_up);
    CHECK(!frame.get_air);
    CHECK(near(0.0f, frame.damage));
    CHECK(breath.is_under());

    frame = breath.tick(0.1f, true);
    CHECK(!frame.went_under);
    CHECK(!frame.came_up);
    CHECK(near(0.0f, frame.damage));
    CHECK(near(0.1f, breath.under()));

    // A short dip does not gasp.
    frame = breath.tick(0.016f, false);
    CHECK(frame.came_up);
    CHECK(!frame.get_air);
    CHECK(!breath.is_under());
    CHECK(near(0.0f, breath.under()));

    // Half a second under does.
    breath.tick(0.016f, true);
    breath.tick(0.5f, true);
    CHECK(near(0.5f, breath.under()));
    frame = breath.tick(0.0f, false);
    CHECK(frame.came_up);
    CHECK(frame.get_air);
    CHECK(!breath.is_under());

    // Reset clears the clock.
    breath.tick(0.25f, true);
    breath.reset();
    CHECK(!breath.is_under());
    CHECK(near(0.0f, breath.under()));
}

void water_breath_drowning_test() {
    WaterBreath breath;
    breath.tick(0.016f, true);
    BreathFrame frame = breath.tick(11.9f, true);
    CHECK(near(0.0f, frame.damage));
    CHECK(!frame.drown);

    frame = breath.tick(0.2f, true);
    CHECK(near(85.0f * 0.2f, frame.damage, 1e-3f));
    CHECK(!frame.went_under);
    CHECK(!frame.came_up);
}

void water_breath_random_test() {
    // Two generators seeded alike produce the same frames.
    WaterBreath a;
    WaterBreath b;
    int bubbles = 0;
    int drowns = 0;
    for (int i = 0; i < 400; ++i) {
        const float dt = 0.125f;
        const BreathFrame fa = a.tick(dt, true);
        const BreathFrame fb = b.tick(dt, true);
        CHECK_EQ(fa.bubbles, fb.bubbles);
        CHECK_EQ(fa.drown, fb.drown);
        CHECK_EQ(fa.damage, fb.damage);
        if (fa.bubbles) {
            ++bubbles;
        }
        if (fa.drown) {
            ++drowns;
        }
        if (i < 95) {
            CHECK(near(0.0f, fa.damage));
        }
    }
    CHECK(bubbles > 0);
    CHECK(drowns > 0);

    // A caller's generator is shared, not copied: the breath draws from it.
    SimRandom shared{7};
    WaterBreath using_shared{&shared};
    using_shared.tick(0.016f, true);
    using_shared.tick(0.125f, true);
    CHECK(shared.draws() > 0);
}

}  // namespace

TEST_SUITE("water") {

TEST_CASE("water: water level clear test") {
    water_level_clear_test();
}

TEST_CASE("water: water level murky test") {
    water_level_murky_test();
}

TEST_CASE("water: water level dry test") {
    water_level_dry_test();
}

TEST_CASE("water: water level glide test") {
    water_level_glide_test();
}

TEST_CASE("water: water look fit test") {
    water_look_fit_test();
}

TEST_CASE("water: water look load test") {
    water_look_load_test();
}

TEST_CASE("water: water look missing test") {
    water_look_missing_test();
}

TEST_CASE("water: water breath constants test") {
    water_breath_constants_test();
}

TEST_CASE("water: water breath transitions test") {
    water_breath_transitions_test();
}

TEST_CASE("water: water breath drowning test") {
    water_breath_drowning_test();
}

TEST_CASE("water: water breath random test") {
    water_breath_random_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
