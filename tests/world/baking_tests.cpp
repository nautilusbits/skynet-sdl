#include "support/test_support.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/render/vertex.h"
#include "formats/game_data.h"
#include "formats/md5.h"
#include "world/baking/bake_inputs.h"
#include "world/baking/block_store.h"
#include "world/baking/map_block.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_ground.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::GameData;
using skynet::formats::md5_hex;
using skynet::baking::BlockInput;
using skynet::baking::BlockStore;
using skynet::baking::BakeInputs;
using skynet::baking::BakeTables;
using skynet::baking::MapBaker;
using skynet::baking::MapBlock;
using skynet::baking::MapGround;

namespace {

std::string test_data_folder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
    return dir;
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
#endif
}

std::string md5_text(const std::string& text) {
    return md5_hex(ByteSpan{
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

void ground_key_tests() {
    const std::string tiles = "0123456789abcdef0123456789abcdef";
    const std::string wld = "fedcba9876543210fedcba9876543210";
    const std::string key = MapGround::key_of(wld, tiles);
    CHECK_EQ(md5_text("mapground 1 tool 1\nTEXTURE.302=" + tiles +
                      "\nWLD=" + wld + "\n"),
             key);
    CHECK_EQ("mapground 1 tool 1 md5 " + key,
             MapGround::source_hash_of(key));
    CHECK_EQ("maps/ground/" + key + ".ground", MapGround::path_of(key));
}

void block_round_trip_tests() {
    MapBlock block;
    block.number = 42;
    block.outdoor = false;
    block.source_hash = "mapblock 3 tool 1 md5 abc";
    block.inputs = {BlockInput{"MAP.042", "m1"}, BlockInput{"PALETTE", "p1"}};
    block.mesh_instances = 3;
    block.enemy_count = 4;
    block.sprite_count = 5;
    block.pickup_count = 6;
    block.model_count = 7;
    block.model_count_with_robots = 8;
    block.missing = {"A.3D", "B.3D"};
    block.missing_robots = {"ROBOT.3D"};
    block.terrain_cells = skynet::TerrainCells{1, 2, 3, 4};

    block.model_textures = {skynet::TextureRef{10, 2, false}};
    block.robot_textures = {skynet::TextureRef{11, 3, true}};
    block.sprite_textures = {skynet::TextureRef{12, 4, false}};

    skynet::baking::BlockBucket bucket;
    bucket.key.flat = 9;
    bucket.key.texture = skynet::TextureRef{20, 1, true};
    bucket.vertices.resize(4);
    bucket.vertices[0].position = retroeng::Vec3{1.0f, 2.0f, 3.0f};
    bucket.vertices[1].position = retroeng::Vec3{4.0f, 5.0f, 6.0f};
    bucket.indices = {0, 1, 2, 0, 2, 3};
    bucket.pieces = {skynet::baking::BlockPiece{1, -2, 0, 6,
                                                      retroeng::Vec3{1, 2, 3},
                                                      retroeng::Vec3{4, 5, 6}}};
    block.world = {bucket};

    skynet::baking::BlockDynamic mesh;
    mesh.offset = 1234;
    mesh.stages = {std::optional<std::vector<skynet::baking::BlockBucket>>(
                       {bucket}),
                   std::nullopt};
    block.dynamic = {mesh};

    skynet::baking::BlockSpriteGroup group;
    group.index = 10 * 128 + 2;
    group.phase = 3;
    group.sprites = {skynet::baking::BlockSprite{
        retroeng::Vec3{7.0f, 8.0f, 9.0f}, retroeng::Vec2{4.0f, 6.0f}, 77}};
    block.sprites = {group};

    skynet::baking::BlockCollider collider;
    collider.offset = 99;
    collider.corners = {retroeng::Vec3{0, 0, 0}, retroeng::Vec3{1, 0, 0},
                        retroeng::Vec3{0, 1, 0}};
    block.colliders = {collider};
    block.collision_missing = {"C.3D"};

    skynet::lights::LampLight lamp;
    lamp.position = retroeng::Vec3{3.0f, 4.0f, 5.0f};
    lamp.colour = retroeng::Vec3{1.0f, 0.5f, 0.25f};
    lamp.range = 800.0f;
    lamp.energy = 2.0f;
    lamp.flicker = true;
    lamp.phase = 1.5f;
    lamp.lifted = true;
    lamp.facing = retroeng::Vec3{0.0f, 0.0f, -1.0f};
    lamp.coherence = 0.75f;
    lamp.model = "LAMP";
    lamp.texture = 2561;
    lamp.entity = 31337;
    block.lamps = {lamp};

    const std::vector<std::uint8_t> bytes = block.to_bytes();
    CHECK_EQ(std::string("SNMB"), std::string(
                                      reinterpret_cast<const char*>(bytes.data()),
                                      4));

    const MapBlock::Source source = MapBlock::read_source(ByteSpan{bytes});
    CHECK_EQ(block.source_hash, source.hash);
    CHECK_EQ(2u, source.inputs.size());
    CHECK(source.ground_path.empty());

    bool asked_for_ground = false;
    const MapBlock::GroundSource grounds =
        [&asked_for_ground](const std::string&) {
            asked_for_ground = true;
            return std::optional<std::vector<std::uint8_t>>();
        };
    const MapBlock read = MapBlock::read(ByteSpan{bytes}, grounds);
    CHECK(!asked_for_ground);
    CHECK_EQ(42, read.number);
    CHECK(!read.outdoor);
    CHECK_EQ(block.source_hash, read.source_hash);
    CHECK_EQ(2u, read.inputs.size());
    CHECK_EQ(block.inputs[0].name, read.inputs[0].name);
    CHECK_EQ(block.inputs[0].md5, read.inputs[0].md5);
    CHECK_EQ(3, read.mesh_instances);
    CHECK_EQ(4, read.enemy_count);
    CHECK_EQ(5, read.sprite_count);
    CHECK_EQ(6, read.pickup_count);
    CHECK_EQ(7, read.model_count);
    CHECK_EQ(8, read.model_count_with_robots);
    CHECK_EQ(2u, read.missing.size());
    CHECK_EQ(1u, read.missing_robots.size());
    CHECK_EQ(1, read.terrain_cells.col);
    CHECK_EQ(2, read.terrain_cells.row);
    CHECK_EQ(3, read.terrain_cells.width);
    CHECK_EQ(4, read.terrain_cells.height);
    CHECK(!read.terrain.has_value());
    CHECK(!read.ground.has_value());
    CHECK(read.ground_path().empty());
    CHECK_EQ(1u, read.model_textures.size());
    CHECK(read.model_textures[0] == (skynet::TextureRef{10, 2, false}));
    CHECK(read.robot_textures[0] == (skynet::TextureRef{11, 3, true}));
    CHECK(read.sprite_textures[0] == (skynet::TextureRef{12, 4, false}));
    CHECK_EQ(1u, read.world.size());
    CHECK(read.world[0].key == bucket.key);
    CHECK_EQ(4u, read.world[0].vertices.size());
    CHECK_EQ(6u, read.world[0].indices.size());
    CHECK_EQ(1u, read.world[0].pieces.size());
    CHECK_EQ(1, read.world[0].pieces[0].cell_x);
    CHECK_EQ(-2, read.world[0].pieces[0].cell_z);
    CHECK_EQ(1u, read.dynamic.size());
    CHECK_EQ(1234, read.dynamic[0].offset);
    CHECK_EQ(2u, read.dynamic[0].stages.size());
    CHECK(read.dynamic[0].stages[0].has_value());
    CHECK(!read.dynamic[0].stages[1].has_value());
    CHECK_EQ(1u, read.sprites.size());
    CHECK_EQ(group.index, read.sprites[0].index);
    CHECK_EQ(3, read.sprites[0].phase);
    CHECK_EQ(1u, read.sprites[0].sprites.size());
    CHECK_EQ(77, read.sprites[0].sprites[0].offset);
    CHECK_EQ(1u, read.colliders.size());
    CHECK_EQ(99, read.colliders[0].offset);
    CHECK_EQ(3u, read.colliders[0].corners.size());
    CHECK_EQ(1u, read.collision_missing.size());
    CHECK_EQ(1u, read.lamps.size());
    CHECK_EQ(800.0f, read.lamps[0].range);
    CHECK(read.lamps[0].flicker);
    CHECK(read.lamps[0].lifted);
    CHECK_EQ("LAMP", read.lamps[0].model);
    CHECK_EQ(2561, read.lamps[0].texture);
    CHECK_EQ(31337, read.lamps[0].entity);

    std::vector<std::uint8_t> garbage = bytes;
    garbage.resize(10);
    CHECK_THROWS(MapBlock::read(ByteSpan{garbage}));

    garbage = bytes;
    garbage[0] = 'X';
    CHECK_THROWS(MapBlock::read(ByteSpan{garbage}));
}

void source_hash_tests() {
    const std::vector<BlockInput> inputs = {
        BlockInput{"PALETTE", "aa"}, BlockInput{"MAP.001", "bb"}};
    const std::string hash = MapBaker::source_hash_of(inputs);
    const std::string expected =
        "mapblock 3 tool 14 md5 " +
        md5_text("MAP.001=bb\nPALETTE=aa\n");
    CHECK_EQ(expected, hash);
    CHECK_EQ(hash, MapBaker::source_hash_of(
                       {BlockInput{"MAP.001", "bb"},
                        BlockInput{"PALETTE", "aa"}}));
}

/// The real data: a bake, its bytes and ground read back, its source hash
/// fresh, and the store's bake/load/stale cycle.
void real_data_tests() {
    const std::string dir = test_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const std::optional<MapBlock> baked = MapBaker::bake(*data, 210);
    CHECK(baked.has_value());
    if (!baked) {
        return;
    }
    CHECK(baked->ground.has_value());
    CHECK(baked->terrain.has_value());
    CHECK(!baked->inputs.empty());
    CHECK_EQ(MapBaker::source_hash_of(baked->inputs), baked->source_hash);
    if (baked->ground) {
        CHECK_EQ(std::size_t{255} * 255 * 4,
                 baked->ground->vertices().size());
        CHECK_EQ(MapGround::source_hash_of(baked->ground->key()),
                 baked->ground->source_hash());
        CHECK_EQ(MapGround::path_of(baked->ground->key()),
                 baked->ground->path());
    }
    if (baked->terrain) {
        CHECK(!baked->terrain->vertices.empty());
        CHECK_EQ(baked->terrain->vertices.size() / 4,
                 static_cast<std::size_t>(baked->terrain_cells.width) *
                     static_cast<std::size_t>(baked->terrain_cells.height));
    }

    {
        BakeInputs inputs(*data, BakeTables::current());
        CHECK_EQ(baked->source_hash,
                 MapBaker::current_source_hash(inputs, baked->inputs));
    }

    const std::vector<std::uint8_t> block_bytes = baked->to_bytes();
    const std::vector<std::uint8_t> ground_bytes =
        baked->ground ? baked->ground->to_bytes()
                      : std::vector<std::uint8_t>();
    const MapBlock read = MapBlock::read(
        ByteSpan{block_bytes},
        [&baked, &ground_bytes](const std::string& path)
            -> std::optional<std::vector<std::uint8_t>> {
            if (baked->ground && path == baked->ground->path()) {
                return ground_bytes;
            }
            return std::nullopt;
        });
    CHECK_EQ(baked->number, read.number);
    CHECK_EQ(baked->outdoor, read.outdoor);
    CHECK_EQ(baked->source_hash, read.source_hash);
    CHECK_EQ(baked->inputs.size(), read.inputs.size());
    CHECK_EQ(baked->world.size(), read.world.size());
    CHECK_EQ(baked->robots.size(), read.robots.size());
    CHECK_EQ(baked->dynamic.size(), read.dynamic.size());
    CHECK_EQ(baked->sprites.size(), read.sprites.size());
    CHECK_EQ(baked->colliders.size(), read.colliders.size());
    CHECK_EQ(baked->lamps.size(), read.lamps.size());
    CHECK(read.ground.has_value());
    CHECK(read.terrain.has_value());
    if (read.ground) {
        CHECK_EQ(baked->ground->key(), read.ground->key());
    }
    if (read.terrain) {
        CHECK_EQ(baked->terrain->vertices.size(),
                 read.terrain->vertices.size());
        CHECK_EQ(baked->terrain->indices.size(),
                 read.terrain->indices.size());
    }

    // A missing ground layer is an error, not a block without one.
    bool threw = false;
    try {
        (void)MapBlock::read(ByteSpan{block_bytes},
                             [](const std::string&)
                                 -> std::optional<std::vector<std::uint8_t>> {
                                 return std::nullopt;
                             });
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
}

void block_store_tests() {
    const std::string dir = test_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const std::filesystem::path mods = unique_temp_dir("skynet_baking_test");

    {
        BlockStore store(mods.string(), *data);
        const std::vector<int> only = {210};
        CHECK_EQ(std::vector<int>{210}, store.stale(false, &only));
        CHECK_EQ(1, store.bake(only));
        CHECK(store.stale(false, &only).empty());

        store.mount();
        const std::shared_ptr<const MapBlock> block = store.load(210);
        CHECK(block != nullptr);
        if (block) {
            CHECK_EQ(210, block->number);
            CHECK(!block->source_hash.empty());
            CHECK(block->ground.has_value());
            CHECK(block->terrain.has_value());
        }

        // The last block is kept for the next entry of the same map.
        if (block) {
            CHECK(store.load(210) == block);
        }

        store.unmount();
    }

    std::error_code ignored;
    std::filesystem::remove_all(mods, ignored);
}

void map_numbers_tests() {
    const std::string dir = test_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const std::vector<int> numbers = MapBaker::map_numbers(*data);
    CHECK(!numbers.empty());
    CHECK(std::is_sorted(numbers.begin(), numbers.end()));
    CHECK(std::find(numbers.begin(), numbers.end(), 210) != numbers.end());
    CHECK_EQ("maps/MAP.210.block", MapBaker::path_of(210));
}

}  // namespace

TEST_SUITE("baking") {

TEST_CASE("baking: ground key tests") {
    ground_key_tests();
}

TEST_CASE("baking: block round trip tests") {
    block_round_trip_tests();
}

TEST_CASE("baking: source hash tests") {
    source_hash_tests();
}

TEST_CASE("baking: map numbers tests") {
    map_numbers_tests();
}

TEST_CASE("baking: real data tests") {
    real_data_tests();
}

TEST_CASE("baking: block store tests") {
    block_store_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
