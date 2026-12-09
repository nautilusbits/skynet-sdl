#include "support/test_support.h"

#include <array>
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
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/height_field.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/wld_terrain.h"
#include "world/collision/level_collision.h"
#include "world/collision/sprite_floor.h"

namespace skynet_tests {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using retroeng::physics::Triangle;
using skynet::formats::ByteSpan;
using skynet::formats::GameData;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;
using skynet::formats::Model3D;
using skynet::formats::WldTerrain;
using skynet::LevelCollision;
using skynet::LevelCollisionLoad;
using skynet::LevelCollisionWorld;

namespace {

class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const std::string base =
            std::filesystem::temp_directory_path().u8string();
        char suffix[128];
        std::snprintf(suffix, sizeof(suffix), "skynet-collision-tests-%d-%d",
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

void write_bytes(const std::string& dir, std::string_view name,
                 const std::vector<std::uint8_t>& bytes) {
    retroeng::FileWriter writer(retroeng::path_join(dir, std::string(name)));
    if (!bytes.empty()) {
        writer.write(bytes.data(), bytes.size());
    }
    writer.close();
}

void write_file(const std::string& dir, std::string_view name,
                const Bytes& bytes) {
    write_bytes(dir, name, bytes.data());
}

bool near(float expected, float actual, float tolerance = 1e-4f) {
    return std::fabs(expected - actual) <= tolerance;
}

bool near_vec(const Vec3& expected, const Vec3& actual,
              float tolerance = 1e-4f) {
    return near(expected.x, actual.x, tolerance) &&
           near(expected.y, actual.y, tolerance) &&
           near(expected.z, actual.z, tolerance);
}

// ---- WLD -----------------------------------------------------------------

/// A WLD of four flat 256 x 256 layers, chunks stored in reverse order.
std::vector<std::uint8_t> wld_bytes() {
    constexpr int chunk_cells = 128 * 128;
    constexpr int chunk_size = 22 + 4 * chunk_cells;
    Bytes bytes;
    bytes.u32(0).u32(2).u32(2).pad_to(0x90);
    const int data_start = 0x90 + 16;
    for (int ci = 0; ci < 4; ++ci) {
        bytes.u32(static_cast<std::uint32_t>(data_start + (3 - ci) * chunk_size));
    }
    for (int slot = 0; slot < 4; ++slot) {
        bytes.zeros(static_cast<std::size_t>(chunk_size));
    }
    return bytes.data();
}

// ---- BSA -----------------------------------------------------------------

void put_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

struct Item {
    std::string name;
    std::vector<std::uint8_t> data;
};

/// An unencrypted BSA of `items`.
std::vector<std::uint8_t> archive(const std::vector<Item>& items) {
    std::vector<std::uint8_t> bytes;
    put_u16(bytes, static_cast<std::uint16_t>(items.size()));
    for (const Item& item : items) {
        bytes.insert(bytes.end(), item.data.begin(), item.data.end());
    }
    for (const Item& item : items) {
        std::vector<std::uint8_t> entry(18, 0);
        for (std::size_t i = 0; i < item.name.size() && i < 13; ++i) {
            entry[i] = static_cast<std::uint8_t>(item.name[i]);
        }
        entry[14] = static_cast<std::uint8_t>(item.data.size());
        entry[15] = static_cast<std::uint8_t>(item.data.size() >> 8);
        entry[16] = static_cast<std::uint8_t>(item.data.size() >> 16);
        entry[17] = static_cast<std::uint8_t>(item.data.size() >> 24);
        bytes.insert(bytes.end(), entry.begin(), entry.end());
    }
    return bytes;
}

// ---- model ---------------------------------------------------------------

/// A v2.7 model of 3 vertices and one triangle, in DOS axes.
Bytes model_bytes() {
    Bytes bytes;
    bytes.ascii("v2.7")
        .u32(3)   // vertices
        .u32(1)   // faces
        .u32(0)
        .u32(0)   // frames
        .u32(0)   // frame table
        .zeros(0x30 - 0x18)
        .u32(0x40)  // vertex block
        .u32(0)     // no normals
        .u32(0)
        .u32(0x40 + 3 * 12);  // face array
    bytes.u32(0).u32(0).u32(0);
    bytes.u32(256).u32(0).u32(0);
    bytes.u32(0).u32(0).u32(256);
    bytes.u8(3).u8(0).u16(0x80).u32(0);
    for (int index : {0, 1, 2}) {
        bytes.u32(static_cast<std::uint32_t>(index * 12))
            .u16(0)
            .u16(0);
    }
    return bytes;
}

// ---- map -----------------------------------------------------------------

/// A 2 x 1 grid map with one name slot; the body follows the grid at 0x2544.
Bytes map_header(std::string_view name, std::uint32_t cell0,
                 std::uint32_t cell1, std::uint32_t outdoor) {
    Bytes bytes;
    bytes.u32(0).u32(2).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    std::string slot(name);
    slot.resize(MapFile::name_length, '\0');
    bytes.raw(reinterpret_cast<const std::uint8_t*>(slot.data()),
              slot.size());
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(outdoor);
    bytes.pad_to(MapFile::grid_offset).u32(cell0).u32(cell1);
    return bytes;
}

/// A 48-byte variant-1 block (frame-0 mesh).
Bytes& mesh_entity(Bytes& bytes, std::uint32_t next, int x, int y, int z,
                   int name_index, int yaw = 0, int pitch = 0,
                   int roll = 0) {
    const auto sub = static_cast<std::uint32_t>(
        static_cast<int>(bytes.size()) + MapFile::head_length);
    return bytes.u32(next)
        .u32(0)
        .u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z))
        .u8(1)
        .u32(sub)
        .u32(static_cast<std::uint32_t>(pitch))
        .u32(static_cast<std::uint32_t>(yaw))
        .u32(static_cast<std::uint32_t>(roll))
        .u16(name_index)
        .u16(100)
        .u16(0)
        .u8(0)
        .u32(0);
}

/// A map of one placed mesh named `name` at the origin.
Bytes map_with_mesh(std::string_view name, std::uint32_t outdoor = 2) {
    constexpr int e1 = 0x2544;
    Bytes bytes = map_header(name, e1, 0, outdoor);
    mesh_entity(bytes, 0, 0, 0, 0, 0);
    return bytes;
}

// ---- tests ---------------------------------------------------------------

void ground_test() {
    const std::vector<std::uint8_t> bytes = wld_bytes();
    const auto wld = WldTerrain::parse(ByteSpan{bytes});
    CHECK(wld.has_value());
    if (!wld) {
        return;
    }

    auto field = LevelCollision::ground(*wld);
    CHECK_EQ(WldTerrain::grid_w, field.corners_x());
    CHECK_EQ(WldTerrain::grid_h, field.corners_z());
    CHECK(near(256.0f, field.cell_size()));
    CHECK(near(0.0f, field.origin().x));
    CHECK(near(-65536.0f, field.origin().y));
    CHECK(near(0.0f, field.corner(0, 0)));
    CHECK(near(0.0f, field.corner(255, 255)));
    CHECK(near(0.0f, field.height_at(128.0f, -65000.0f)));

    CollisionWorld world;
    world.add(field);
    Hit hit;
    CHECK(world.sweep_sphere(Vec3{128.0f, 50.0f, -65000.0f}, 5.0f,
                             Vec3{0.0f, -100.0f, 0.0f}, hit));
    CHECK(near(0.45f, hit.time, 1e-3f));
    CHECK(near_vec(Vec3{0.0f, 1.0f, 0.0f}, hit.normal, 1e-3f));
}

void placement_test() {
    MapEntity entity;
    entity.x = 100;
    entity.y = -200;
    entity.z = 300;
    const Mat4 placed = LevelCollision::placement(entity);
    CHECK(near_vec(Vec3{101.0f, 202.0f, -297.0f},
                   placed.transform_point(Vec3{1.0f, 2.0f, 3.0f})));

    // Yaw 512 of 2048 is a quarter turn: +X goes to -Z.
    entity = MapEntity{};
    entity.yaw = 512;
    const Mat4 yawed = LevelCollision::placement(entity);
    CHECK(near_vec(Vec3{0.0f, 0.0f, -1.0f},
                   yawed.transform_point(Vec3{1.0f, 0.0f, 0.0f})));

    // Pitch 512: +Y goes to +Z (System.Numerics' CreateRotationX).
    entity = MapEntity{};
    entity.pitch = 512;
    const Mat4 pitched = LevelCollision::placement(entity);
    CHECK(near_vec(Vec3{0.0f, 0.0f, 1.0f},
                   pitched.transform_point(Vec3{0.0f, 1.0f, 0.0f})));

    // Roll 512 (negated): +X goes to -Y.
    entity = MapEntity{};
    entity.roll = 512;
    const Mat4 rolled = LevelCollision::placement(entity);
    CHECK(near_vec(Vec3{0.0f, -1.0f, 0.0f},
                   rolled.transform_point(Vec3{1.0f, 0.0f, 0.0f})));
}

void faces_test() {
    const Bytes bytes = model_bytes();
    const auto model = Model3D::parse(bytes);
    CHECK(model.has_value());
    if (!model) {
        return;
    }

    const auto triangles = LevelCollision::faces(*model);
    CHECK_EQ(static_cast<std::size_t>(1), triangles.size());
    if (triangles.empty()) {
        return;
    }
    CHECK(near_vec(Vec3{0.0f, 0.0f, 0.0f}, triangles[0][0]));
    CHECK(near_vec(Vec3{1.0f, 0.0f, 0.0f}, triangles[0][1]));
    CHECK(near_vec(Vec3{0.0f, 0.0f, -1.0f}, triangles[0][2]));
}

void build_missing_test() {
    TempDir dir;
    write_file(dir.path(), "MDMDMAP2.BSA", Bytes{});
    const auto data = GameData::open(dir.path());
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const Bytes bytes = map_with_mesh("GONE");
    const auto map = MapFile::parse(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const LevelCollisionWorld world =
        LevelCollision::build(*data, *map, nullptr);
    CHECK_EQ(0, world.stats.meshes);
    CHECK_EQ(0, world.stats.triangles);
    CHECK(world.stats.missing == std::vector<std::string>{"GONE.3D"});
    CHECK(!world.grid);
    CHECK(world.world->sources().empty());
}

void build_skip_test() {
    TempDir dir;
    write_file(dir.path(), "MDMDMAP2.BSA", Bytes{});
    const auto data = GameData::open(dir.path());
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const Bytes bytes = map_with_mesh("BOX");
    const auto map = MapFile::parse(bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const LevelCollisionWorld world = LevelCollision::build(
        *data, *map, nullptr,
        [](const MapEntity& entity) { return entity.file_offset == 0x2544; });
    CHECK_EQ(0, world.stats.meshes);
    CHECK_EQ(0, world.stats.triangles);
    CHECK(world.stats.missing.empty());
}

void load_test() {
    TempDir dir;
    const std::vector<std::uint8_t> model = model_bytes().data();
    write_bytes(dir.path(), "MDMDMAP2.BSA",
                archive({Item{"MAP.001", map_with_mesh("BOX", 1).data()}}));
    write_bytes(dir.path(), "MDMDOBJS.BSA",
                archive({Item{"BOX.3D", model}}));
    write_bytes(dir.path(), "WLD.001", wld_bytes());

    const auto data = GameData::open(dir.path());
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const auto loaded = LevelCollision::load(*data, 1);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }

    CHECK(loaded->map.is_outdoor());
    CHECK(loaded->wld.has_value());
    CHECK_EQ(1, loaded->collision.stats.meshes);
    CHECK_EQ(1, loaded->collision.stats.triangles);
    CHECK(loaded->collision.stats.missing.empty());
    CHECK(loaded->collision.ground != nullptr);
    CHECK(loaded->collision.grid != nullptr);
    CHECK_EQ(static_cast<std::size_t>(2),
             loaded->collision.world->sources().size());

    if (loaded->collision.grid) {
        const std::vector<Triangle>& triangles =
            loaded->collision.grid->triangles();
        CHECK_EQ(static_cast<std::size_t>(1), triangles.size());
        if (!triangles.empty()) {
            CHECK_EQ(0x2544, triangles[0].owner);
            CHECK(near_vec(Vec3{0.0f, 0.0f, 0.0f}, triangles[0].a));
            CHECK(near_vec(Vec3{1.0f, 0.0f, 0.0f}, triangles[0].b));
            CHECK(near_vec(Vec3{0.0f, 0.0f, -1.0f}, triangles[0].c));
        }
    }

    // A missing map is nullopt.
    CHECK(!LevelCollision::load(*data, 2).has_value());
}

void sprite_floor_test() {
    using retroeng::physics::TriangleGrid;
    using skynet::collision::SpriteFloor;

    // A floor at y = 8 under the record, and a face pointing down (which is
    // not a floor).
    TriangleGrid grid({Triangle{Vec3{-4.0f, 8.0f, -4.0f},
                                Vec3{4.0f, 8.0f, 4.0f},
                                Vec3{4.0f, 8.0f, -4.0f}},
                       Triangle{Vec3{-1.0f, 30.0f, -1.0f},
                                Vec3{1.0f, 30.0f, -1.0f},
                                Vec3{0.0f, 30.0f, 1.0f}}});
    CollisionWorld world;
    world.add(grid);

    // The record's Y is 20: the billboard's foot 4, the floor 8.
    const std::optional<float> below =
        SpriteFloor::below(world, Vec3{0.0f, 20.0f, 0.0f});
    CHECK(below.has_value());
    if (below) {
        CHECK(near(8.0f, *below));
    }

    // Off the floor's side there is none.
    CHECK(!SpriteFloor::below(world, Vec3{40.0f, 20.0f, 0.0f}).has_value());

    // A record placed into the floor still finds it (above = 4).
    const std::optional<float> shallow =
        SpriteFloor::below(world, Vec3{0.0f, 7.0f, 0.0f});
    CHECK(shallow.has_value());
    if (shallow) {
        CHECK(near(8.0f, *shallow));
    }
}

}  // namespace

TEST_SUITE("collision") {

TEST_CASE("collision: ground test") {
    ground_test();
}

TEST_CASE("collision: placement test") {
    placement_test();
}

TEST_CASE("collision: faces test") {
    faces_test();
}

TEST_CASE("collision: build missing test") {
    build_missing_test();
}

TEST_CASE("collision: build skip test") {
    build_skip_test();
}

TEST_CASE("collision: load test") {
    load_test();
}

TEST_CASE("collision: sprite floor test") {
    sprite_floor_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
