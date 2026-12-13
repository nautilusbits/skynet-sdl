#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/height_field.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "gameplay/player/player_start.h"

namespace skynet_tests {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::HeightField;
using retroeng::physics::SphereBody;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::formats::ByteSpan;
using skynet::formats::MapFile;
using skynet::formats::WldTerrain;
using skynet::PlayerStart;
using skynet::PlayerStartPosition;

namespace {

bool near(float expected, float actual, float tolerance = 1e-4f) {
    return std::fabs(expected - actual) <= tolerance;
}

bool near_vec(const Vec3& expected, const Vec3& actual,
              float tolerance = 1e-4f) {
    return near(expected.x, actual.x, tolerance) &&
           near(expected.y, actual.y, tolerance) &&
           near(expected.z, actual.z, tolerance);
}

// ---- maps ----------------------------------------------------------------

/// One record of a synthetic map.
struct Elem {
    enum class Kind { Mesh, Sprite };

    Kind kind = Kind::Mesh;
    int x = 0;
    int y = 0;
    int z = 0;
    int sprite = 0;
    int name = 0;
};

Elem sprite(int x, int y, int z, int sprite_index) {
    return Elem{Elem::Kind::Sprite, x, y, z, sprite_index, 0};
}

Elem mesh(int x, int y, int z, int name_index = 0) {
    return Elem{Elem::Kind::Mesh, x, y, z, 0, name_index};
}

int marker_sprite(int type) {
    return MapFile::marker_bank * 128 + type;
}

std::size_t block_size(Elem::Kind kind) {
    return kind == Elem::Kind::Sprite ? 36u : 48u;
}

/// A one-row map whose grid cells point at `elems`, chained in order.
Bytes build_map(const std::vector<Elem>& elems) {
    const int width = std::max(1, static_cast<int>(elems.size()));
    const auto body_start =
        static_cast<std::uint32_t>(MapFile::grid_offset + width * 4);

    std::vector<std::uint32_t> offsets;
    auto at = body_start;
    for (const Elem& elem : elems) {
        offsets.push_back(at);
        at += static_cast<std::uint32_t>(block_size(elem.kind));
    }

    Bytes bytes;
    bytes.u32(0).u32(static_cast<std::uint32_t>(width)).u32(1)
        .u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(2);
    bytes.pad_to(MapFile::grid_offset);
    for (int i = 0; i < width; ++i) {
        bytes.u32(i < static_cast<int>(elems.size())
                      ? offsets[static_cast<std::size_t>(i)]
                      : 0);
    }

    for (std::size_t i = 0; i < elems.size(); ++i) {
        const Elem& elem = elems[i];
        const std::uint32_t next =
            i + 1 < elems.size() ? offsets[i + 1] : 0;
        const auto sub = static_cast<std::uint32_t>(bytes.size() +
                                                    MapFile::head_length);
        bytes.u32(next)
            .u32(0)
            .u32(static_cast<std::uint32_t>(elem.x))
            .u32(static_cast<std::uint32_t>(elem.y))
            .u32(static_cast<std::uint32_t>(elem.z));
        if (elem.kind == Elem::Kind::Sprite) {
            bytes.u8(3)
                .u32(sub)
                .u16(elem.sprite)
                .u16(0)
                .u8(0)
                .u8(0)
                .u32(0)
                .u8(0);
        } else {
            bytes.u8(1)
                .u32(sub)
                .u32(0)  // pitch
                .u32(0)  // yaw
                .u32(0)  // roll
                .u16(elem.name)
                .u16(100)
                .u16(0)
                .u8(0)
                .u32(0);
        }
    }

    return bytes;
}

std::optional<MapFile> parse_map(const Bytes& bytes) {
    return MapFile::parse(ByteSpan{bytes.data()});
}

/// A WLD of four flat layers whose height bytes are all `height_index`.
std::vector<std::uint8_t> wld_bytes(int height_index) {
    constexpr int chunk_cells = 128 * 128;
    constexpr int chunk_size = 22 + 4 * chunk_cells;
    Bytes bytes;
    bytes.u32(0).u32(2).u32(2).pad_to(0x90);
    const int data_start = 0x90 + 16;
    for (int ci = 0; ci < 4; ++ci) {
        bytes.u32(static_cast<std::uint32_t>(data_start +
                                             (3 - ci) * chunk_size));
    }
    for (int slot = 0; slot < 4; ++slot) {
        bytes.zeros(22);
        for (int i = 0; i < chunk_cells; ++i) {
            bytes.u8(height_index);
        }
        bytes.zeros(static_cast<std::size_t>(3 * chunk_cells));
    }
    return bytes.data();
}

// ---- find ----------------------------------------------------------------

void find_marker_test() {
    const Bytes bytes = build_map({
        sprite(10, -100, 20, marker_sprite(0)),
        sprite(-1000, -100, 20, marker_sprite(1)),
        sprite(60, -100, 20, marker_sprite(1)),
    });
    const auto map = parse_map(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const PlayerStartPosition start = PlayerStart::find(*map, nullptr);
    CHECK(start.found);
    // The feet at marker 0's floor level + 0x10, in level axes.
    CHECK(near_vec(Vec3{10.0f, 84.0f, -20.0f}, start.feet));
    // The nearest marker 1 lies to +X: yaw turns -Z to +X.
    CHECK(near(-1.5707964f, start.yaw, 1e-4f));
}

void find_lift_test() {
    const std::vector<std::uint8_t> wld_data = wld_bytes(10);
    const auto wld = WldTerrain::parse(ByteSpan{wld_data});
    CHECK(wld.has_value());
    if (!wld) {
        return;
    }
    CHECK(near(160.0f, static_cast<float>(wld->height_at(0.0, 0.0))));

    // The marker's floor (0) is below the ground (160): lift to 164.
    const Bytes below = build_map({
        sprite(1000, -16, 2000, marker_sprite(0)),
    });
    const auto below_map = parse_map(below);
    CHECK(below_map.has_value());
    if (below_map) {
        const PlayerStartPosition start =
            PlayerStart::find(*below_map, &*wld);
        CHECK(start.found);
        CHECK(near_vec(Vec3{1000.0f, 164.0f, -2000.0f}, start.feet));
        CHECK(near(0.0f, start.yaw));
    }

    // Above the ground: unchanged.
    const Bytes above = build_map({
        sprite(0, -400, 0, marker_sprite(0)),
    });
    const auto above_map = parse_map(above);
    CHECK(above_map.has_value());
    if (above_map) {
        const PlayerStartPosition lifted =
            PlayerStart::find(*above_map, &*wld);
        CHECK(near(384.0f, lifted.feet.y));
        const PlayerStartPosition plain =
            PlayerStart::find(*above_map, nullptr);
        CHECK(near(384.0f, plain.feet.y));
    }
}

void find_fallback_test() {
    // No marker 0: above the middle of the meshes.
    const Bytes bytes = build_map({
        mesh(100, 0, 200),
        mesh(300, 0, -200),
    });
    const auto map = parse_map(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const PlayerStartPosition start = PlayerStart::find(*map, nullptr);
    CHECK(!start.found);
    CHECK(near(0.0f, start.yaw));
    CHECK(near_vec(Vec3{200.0f, 1000.0f, 0.0f}, start.feet));

    const std::vector<std::uint8_t> wld_data = wld_bytes(10);
    const auto wld = WldTerrain::parse(ByteSpan{wld_data});
    CHECK(wld.has_value());
    if (wld) {
        const PlayerStartPosition grounded =
            PlayerStart::find(*map, &*wld);
        CHECK(!grounded.found);
        CHECK(near_vec(Vec3{200.0f, 1160.0f, 0.0f}, grounded.feet));
    }

    // An empty map starts above the middle of the world.
    const Bytes empty_bytes = build_map({});
    const auto empty = parse_map(empty_bytes);
    CHECK(empty.has_value());
    if (empty) {
        const PlayerStartPosition centre = PlayerStart::find(*empty, nullptr);
        CHECK(!centre.found);
        CHECK(near_vec(Vec3{128.0f * 256.0f, 1000.0f,
                            128.0f * 256.0f -
                                static_cast<float>(WldTerrain::z_flip_k)},
                       centre.feet));
    }
}

void find_marker_set_test() {
    const Bytes bytes = build_map({
        sprite(0, -16, 0, marker_sprite(5)),
        sprite(100, -16, 0, marker_sprite(6)),
        mesh(500, 0, 0),
    });
    const auto map = parse_map(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const PlayerStartPosition doorway = PlayerStart::find(*map, nullptr, 5);
    CHECK(doorway.found);
    CHECK(near_vec(Vec3{0.0f, 0.0f, 0.0f}, doorway.feet));
    CHECK(near(-1.5707964f, doorway.yaw, 1e-4f));

    // A set the map lacks falls back to the map's own start.
    const PlayerStartPosition missing = PlayerStart::find(*map, nullptr, 9);
    CHECK(!missing.found);
    CHECK(near_vec(Vec3{500.0f, 1000.0f, 0.0f}, missing.feet));

    const PlayerStartPosition plain = PlayerStart::find(*map, nullptr, 0);
    CHECK(!plain.found);
    CHECK(near_vec(missing.feet, plain.feet));
}

/// No marker 0 (MAP.251): the map's first spawn set, where its doorways bring
/// him in, not the air over its middle (he landed on the roof). Markers 2
/// (robot) and 6 (music) and the border boxes 30-39 are no sets.
void find_first_set_test() {
    const Bytes bytes = build_map({
        sprite(900, -16, 0, marker_sprite(2)),
        sprite(800, -16, 0, marker_sprite(6)),
        sprite(700, -16, 0, marker_sprite(30)),
        sprite(0, -16, 0, marker_sprite(12)),
        sprite(100, -16, 0, marker_sprite(13)),
        sprite(50, -16, 50, marker_sprite(14)),
        mesh(500, 0, 0),
    });
    const auto map = parse_map(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const PlayerStartPosition start = PlayerStart::find(*map, nullptr);
    CHECK(start.found);
    CHECK(near_vec(Vec3{0.0f, 0.0f, 0.0f}, start.feet));
    CHECK(near(-1.5707964f, start.yaw, 1e-4f));
}

// ---- clear ---------------------------------------------------------------

void clear_test() {
    // A flat floor at y = 0, and a wall at x = 1000 from z -30000 to -10000.
    std::vector<float> corner_heights(256u * 256u, 0.0f);
    HeightField floor(std::move(corner_heights), 256, 256, 256.0f,
                      Vec2{0.0f, -65536.0f});
    TriangleGrid wall(std::vector<Triangle>{
        Triangle{Vec3{1000.0f, -500.0f, -30000.0f},
                 Vec3{1000.0f, 500.0f, -30000.0f},
                 Vec3{1000.0f, 500.0f, -10000.0f}, 0},
        Triangle{Vec3{1000.0f, -500.0f, -30000.0f},
                 Vec3{1000.0f, 500.0f, -10000.0f},
                 Vec3{1000.0f, -500.0f, -10000.0f}, 0},
    });

    CollisionWorld world;
    world.add(floor);
    world.add(wall);
    const SphereBody body = SphereBody::stack(40.0f, 160.0f, 3);

    // The wall holds the feet and the first four ring-50 spots; the fifth
    // (120 degrees, away from the wall) is free and has the floor under it.
    const Vec3 feet{970.0f, 0.0f, -20000.0f};
    const Vec3 clear = PlayerStart::clear(world, body, feet);
    CHECK(near(945.0f, clear.x, 1e-2f));
    CHECK(near(0.0f, clear.y, 1e-2f));
    CHECK(near(-19956.699f, clear.z, 1e-2f));
    CHECK(near(50.0f, (clear - feet).length(), 1e-2f));

    // An empty world leaves the feet where they were.
    CollisionWorld empty;
    const Vec3 free = PlayerStart::clear(empty, body, Vec3{5.0f, 10.0f, 15.0f});
    CHECK(near_vec(Vec3{5.0f, 10.0f, 15.0f}, free));

    // A marker floating 60 over its floor under a low ceiling (FS MAP.050's
    // pipe mouth over the pad SEWRENTR): the soldier drops onto the floor, as
    // DOS, rather than moving off the pad.
    TriangleGrid ceiling(std::vector<Triangle>{
        Triangle{Vec3{-1000.0f, 210.0f, -1000.0f},
                 Vec3{1000.0f, 210.0f, -1000.0f},
                 Vec3{1000.0f, 210.0f, 1000.0f}, 0},
        Triangle{Vec3{-1000.0f, 210.0f, -1000.0f},
                 Vec3{1000.0f, 210.0f, 1000.0f},
                 Vec3{-1000.0f, 210.0f, 1000.0f}, 0},
    });
    CollisionWorld pipe;
    pipe.add(floor);
    pipe.add(ceiling);
    const Vec3 dropped =
        PlayerStart::clear(pipe, body, Vec3{500.0f, 60.0f, -500.0f});
    CHECK(near_vec(Vec3{500.0f, 0.0f, -500.0f}, dropped));
}

/// A floor slab at `y`, 2000 wide round the origin, facing `up` or down.
TriangleGrid slab(float y, bool up) {
    const Vec3 a{-1000.0f, y, -1000.0f};
    const Vec3 b{1000.0f, y, -1000.0f};
    const Vec3 c{1000.0f, y, 1000.0f};
    const Vec3 d{-1000.0f, y, 1000.0f};
    return up ? TriangleGrid(std::vector<Triangle>{Triangle{a, d, c, 0},
                                                   Triangle{a, c, b, 0}})
              : TriangleGrid(std::vector<Triangle>{Triangle{a, b, c, 0},
                                                   Triangle{a, c, d, 0}});
}

/// DOS's foot init probes once at the arrival (v1.01 0x12c10c): from 0x50
/// over the feet to 0x64 under them, faces that look up only. A floor out
/// of that reach leaves the feet where they are; nothing moves him aside.
void ground_test() {
    const Vec3 feet{0.0f, 500.0f, 0.0f};
    const auto stand = [&feet](float y, bool up) {
        TriangleGrid floor = slab(y, up);
        CollisionWorld world;
        world.add(floor);
        return PlayerStart::ground(world, nullptr, feet);
    };

    CHECK(near_vec(Vec3{0.0f, 560.0f, 0.0f}, stand(560.0f, true)));
    CHECK(near_vec(Vec3{0.0f, 410.0f, 0.0f}, stand(410.0f, true)));
    CHECK(near_vec(feet, stand(390.0f, true)));
    CHECK(near_vec(feet, stand(590.0f, true)));
    CHECK(near_vec(feet, stand(540.0f, false)));
}

}  // namespace

TEST_SUITE("player_start") {

TEST_CASE("player_start: find marker test") {
    find_marker_test();
}

TEST_CASE("player_start: find lift test") {
    find_lift_test();
}

TEST_CASE("player_start: find fallback test") {
    find_fallback_test();
}

TEST_CASE("player_start: find marker set test") {
    find_marker_set_test();
}

TEST_CASE("player_start: find first set test") {
    find_first_set_test();
}

TEST_CASE("player_start: clear test") {
    clear_test();
}

TEST_CASE("player_start: ground test") {
    ground_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
