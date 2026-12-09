// Ports the C# 1.2-1.6 world bake tests: MoverFaceTests (#72), SpriteAnchorTests
// (#45, #59), PickupHeightTests' baked feet (#21), BorrowedGroundTests (#27),
// MeshSeamTests (#55), SpriteModelShiftTests (#59) and the block stamp tests
// of MapBlockTests. The data tests run with SKYNET_TEST_DATA (SkyNET's
// folder; Future Shock's found beside it) and pass without.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/render/vertex.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "world/baking/block_store.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_block.h"
#include "world/baking/mover_faces.h"
#include "world/collision/level_collision.h"
#include "render/level.h"
#include "world/sprite_rules.h"

namespace skynet_tests {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Vertex;
using skynet::formats::GameData;
using skynet::formats::GameDataLocator;
using skynet::formats::MapEntity;
using skynet::Level;
using skynet::LevelCollision;
using skynet::SpriteRules;
using skynet::baking::BlockBucket;
using skynet::baking::BlockDynamic;
using skynet::baking::BlockSprite;
using skynet::baking::BlockStore;
using skynet::baking::MapBaker;
using skynet::baking::MapBlock;
using skynet::baking::MoverFaces;
using skynet::baking::MoverPath;

namespace {

bool near(float expected, float actual, float tolerance) {
    return std::fabs(expected - actual) <= tolerance;
}

// ---------------------------------------------------------------- mover faces

/// A quad facing `normal` (+X or -X) on the plane x = `x`, spanning y and z
/// from `from` to `to`, wound to face that way.
BlockBucket quad(float x, float normal, float from, float to) {
    const std::uint32_t packed = Vertex::pack_normal(Vec3{normal, 0.0f, 0.0f});
    const std::vector<Vec3> corners =
        normal > 0.0f ? std::vector<Vec3>{{x, from, from},
                                          {x, to, from},
                                          {x, to, to},
                                          {x, from, to}}
                      : std::vector<Vec3>{{x, from, from},
                                          {x, from, to},
                                          {x, to, to},
                                          {x, to, from}};
    BlockBucket bucket;
    bucket.key.flat = 1;
    for (const Vec3& c : corners) {
        bucket.vertices.push_back(Vertex(c, Vec2{}, Vertex::white, packed));
    }
    bucket.indices = {0, 1, 2, 0, 2, 3};
    return bucket;
}

float x_of(const BlockBucket& b) {
    float sum = 0.0f;
    for (const Vertex& v : b.vertices) {
        sum += v.position.x;
    }
    return sum / static_cast<float>(b.vertices.size());
}

// A door 16 thick flush with the walls on both sides: each side lifts out of
// its wall; a side with no wall on its plane stays.
void flush_door_lifts_both_sides_test() {
    const std::vector<BlockBucket> world = {quad(0.0f, -1.0f, -200.0f, 200.0f),
                                            quad(16.0f, 1.0f, -200.0f, 200.0f)};
    BlockDynamic door{1, {std::vector<BlockBucket>{
                             quad(0.0f, -1.0f, 0.0f, 100.0f),
                             quad(16.0f, 1.0f, 0.0f, 100.0f),
                             quad(40.0f, 1.0f, 0.0f, 100.0f)}}};

    const auto lifted =
        MoverFaces::separate(world, {MoverPath{door, {Vec3{}}}});
    const std::vector<BlockBucket>& stage = *lifted[0].stages[0];
    CHECK(near(-MoverFaces::gap, x_of(stage[0]), 1e-3f));
    CHECK(near(16.0f + MoverFaces::gap, x_of(stage[1]), 1e-3f));
    CHECK(near(40.0f, x_of(stage[2]), 1e-3f));
}

// A door that slides onto a wall's plane only part way along its travel lifts
// too; one that only touches the wall along an edge does not.
void slide_into_wall_lifts_test() {
    const std::vector<BlockBucket> world = {
        quad(0.0f, -1.0f, 200.0f, 400.0f)};
    BlockDynamic sliding{1, {std::vector<BlockBucket>{
                                quad(0.0f, -1.0f, 0.0f, 100.0f)}}};
    BlockDynamic touching{2, {std::vector<BlockBucket>{
                                 quad(0.0f, -1.0f, 100.0f, 200.0f)}}};

    const auto lifted = MoverFaces::separate(
        world, {MoverPath{sliding, {Vec3{}, Vec3{0.0f, 150.0f, 150.0f}}},
                MoverPath{touching, {Vec3{}}}});
    CHECK(near(-MoverFaces::gap, x_of((*lifted[0].stages[0])[0]), 1e-3f));
    CHECK(near(0.0f, x_of((*lifted[1].stages[0])[0]), 1e-3f));
}

// #59: a sprite drawn as a mod's model follows its record's jump, and stands
// on the floor under its record when there is one.
void model_foot_test() {
    const Vec3 foot = Level::model_foot(Vec3{33169.0f, -2816.0f, -38300.0f},
                                        Vec2{63.0f, 143.0f},
                                        Vec3{0.0f, 0.0f, 512.0f}, std::nullopt);
    CHECK(near(33169.0f, foot.x, 1e-3f));
    CHECK(near(-2816.0f - 71.5f, foot.y, 1e-3f));
    CHECK(near(-37788.0f, foot.z, 1e-3f));

    const Vec3 floor = Level::model_foot(Vec3{10.0f, 20.0f, 30.0f},
                                         Vec2{8.0f, 10.0f}, Vec3{}, 12.0f);
    CHECK(near(12.0f, floor.y, 1e-3f));
}

// Indoors the foot is SpriteRules::indoor_sprite_lift under the record.
void indoor_foot_test() {
    MapEntity e;
    e.y = -100;
    CHECK(near(100.0f - SpriteRules::indoor_sprite_lift,
               SpriteRules::foot(e, nullptr, nullptr), 1e-3f));
}

// ---------------------------------------------------------------- data

std::string skynet_dir() {
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
}

std::unique_ptr<GameData> skynet_data() {
    const std::string dir = skynet_dir();
    return dir.empty() ? nullptr : GameData::open(dir);
}

std::unique_ptr<GameData> shock_data() {
    const std::string dir = skynet_dir();
    if (dir.empty()) {
        return nullptr;
    }
    const std::optional<std::string> fs = GameDataLocator::other_game_dir(dir);
    return fs ? GameData::open(*fs, dir) : nullptr;
}

std::vector<BlockSprite> sprites_of(const MapBlock& block) {
    std::vector<BlockSprite> all;
    for (const auto& g : block.sprites) {
        all.insert(all.end(), g.sprites.begin(), g.sprites.end());
    }
    return all;
}

const BlockSprite* sprite_at(const std::vector<BlockSprite>& sprites,
                             int offset) {
    for (const BlockSprite& s : sprites) {
        if (s.offset == offset) {
            return &s;
        }
    }
    return nullptr;
}

// Indoors DOS centres a map sprite on its record (v1.01 0x136f3f mode 1 ->
// 0x14f0dc): every billboard's centre is its record's point.
void assert_centred(const GameData& data, int number) {
    const auto map = data.load_map(number);
    const auto block = MapBaker::bake(data, number);
    CHECK((map.has_value() && block.has_value()));
    if (!map || !block) {
        return;
    }

    CHECK(!map->is_outdoor());
    const std::vector<BlockSprite> sprites = sprites_of(*block);
    CHECK(!sprites.empty());
    for (const BlockSprite& s : sprites) {
        const MapEntity* e = map->try_get_entity_at(s.offset);
        CHECK((e != nullptr && near(static_cast<float>(-e->y), s.centre.y, 0.01f)));
    }
}

// The foot a baked item's record asks for: the mesh top under it, else 16
// under it but not under the ground (#21).
void assert_items_on_records(const GameData& data, int number) {
    const auto block = MapBaker::bake(data, number);
    const auto map = data.load_map(number);
    const auto wld = data.load_wld(number);
    CHECK((block.has_value() && map.has_value() && wld.has_value()));
    if (!block || !map || !wld) {
        return;
    }

    auto meshes = LevelCollision::build(data, *map, nullptr);
    constexpr float reach = 32.0f;
    int items = 0;
    for (const auto& g : block->sprites) {
        if (!SpriteRules::is_item(g.index)) {
            continue;
        }
        for (const BlockSprite& s : g.sprites) {
            const MapEntity* e = map->try_get_entity_at(s.offset);
            if (e == nullptr) {
                continue;
            }
            retroeng::physics::Hit hit;
            const Vec3 from{static_cast<float>(e->x),
                            static_cast<float>(-e->y) + 4.0f,
                            static_cast<float>(-e->z)};
            const bool top = meshes.world->raycast(
                from, Vec3{0.0f, -1.0f, 0.0f}, reach + 4.0f, hit);
            const float terrain = static_cast<float>(wld->height_at(e->x, e->z));
            const float expected =
                top ? hit.point.y
                    : std::max(terrain, static_cast<float>(-e->y) -
                                            SpriteRules::indoor_sprite_lift);
            CHECK(near(expected, s.centre.y - s.size.y / 2.0f, 1.0f));
            ++items;
        }
    }
    CHECK(items > 0);
}

void skynet_bake_test() {
    const auto data = skynet_data();
    if (!data) {
        return;
    }
    assert_centred(*data, 231);
    assert_items_on_records(*data, 230);
}

void shock_bake_test() {
    const auto data = shock_data();
    if (!data) {
        std::fprintf(stderr, "world bake: no Future Shock data, skipped\n");
        return;
    }

    // Bishop's billboard on MAP.151 (202/18, record Y 2816).
    constexpr int bishop = 0x9E7B;
    const auto bishop_map = MapBaker::bake(*data, 151);
    CHECK(bishop_map.has_value());
    if (bishop_map) {
        const auto sprites = sprites_of(*bishop_map);
        const BlockSprite* s = sprite_at(sprites, bishop);
        CHECK((s != nullptr && near(-2816.0f, s->centre.y, 0.01f)));
    }
    assert_centred(*data, 151);

    // Outdoors too: the lamp under MAP.010's conveyor hangs (#45).
    constexpr int conveyor_lamp = 0xFBC4;
    const auto outdoor = MapBaker::bake(*data, 10);
    CHECK(outdoor.has_value());
    if (outdoor) {
        const auto sprites = sprites_of(*outdoor);
        const BlockSprite* s = sprite_at(sprites, conveyor_lamp);
        CHECK((s != nullptr && near(1089.0f, s->centre.y, 0.01f)));
    }
    assert_items_on_records(*data, 10);

    // No WLD of their own: the best fit's ground, baked and collided (#27).
    for (int number : {29, 40, 80, 114, 171}) {
        CHECK(!data->load_wld(number).has_value());
        const auto block = MapBaker::bake(*data, number);
        CHECK((block.has_value() && block->terrain.has_value()));
        const auto level = LevelCollision::load(*data, number);
        CHECK((level.has_value() && level->wld.has_value()));
    }

    // MAP.035's sewer joint (CORA403J against CORA4003, z 19880) meets: no
    // two corners closer than a unit (#55).
    const auto sewer = MapBaker::bake(*data, 35);
    CHECK(sewer.has_value());
    if (sewer) {
        std::vector<Vec3> ring;
        for (const BlockBucket& b : sewer->world) {
            for (const Vertex& v : b.vertices) {
                const Vec3& p = v.position;
                if (std::fabs(p.z + 19880.0f) < 1.0f && p.x > 17640.0f &&
                    p.x < 17790.0f &&
                    std::find(ring.begin(), ring.end(), p) == ring.end()) {
                    ring.push_back(p);
                }
            }
        }
        CHECK(!ring.empty());
        int cracks = 0;
        for (const Vec3& a : ring) {
            for (const Vec3& b : ring) {
                if (a != b && retroeng::distance(a, b) < 1.0f) {
                    ++cracks;
                }
            }
        }
        CHECK_EQ(0, cracks);
    }
}

// ---------------------------------------------------------------- stamp

/// A throw-away folder, removed when the test ends.
class Scratch {
public:
    Scratch() {
        path_ = unique_temp_dir("skynet_world_bake");
    }
    ~Scratch() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    std::string operator/(const std::string& name) const {
        return (path_ / name).string();
    }

private:
    std::filesystem::path path_;
};

/// MAP.211's block goes stale behind the stamp's back: its copy of the source
/// hash no longer matches its inputs, with the file's size and time kept.
void spoil_211(const std::string& folder) {
    const std::string path = folder + "/" + MapBaker::path_of(211);
    std::vector<std::uint8_t> bytes = read_file(path);
    const std::string hash =
        skynet::baking::MapBlock::read_source(
            skynet::formats::ByteSpan{bytes})
            .hash;
    const auto time = std::filesystem::last_write_time(path);
    const std::string text(bytes.begin(), bytes.end());
    const std::size_t at = text.find(hash) + hash.size() - 1;
    bytes[at] = static_cast<std::uint8_t>(bytes[at] == '0' ? '1' : '0');
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    std::filesystem::last_write_time(path, time);
}

void write_text(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

/// Writes `text` at `path`, its folders made first.
void write_into(const std::string& path, const std::string& text) {
    std::filesystem::create_directories(
        std::filesystem::path(path).parent_path());
    write_text(path, text);
}

// The system mod is this data set's two layers: a hand-made mods/skynet/ over
// the cache's skynet/; the other data set's mods/shock/ is not mounted.
void system_mod_tests() {
    const auto data = skynet_data();
    if (!data) {
        return;
    }

    const Scratch temp;
    BlockStore store(temp / "mods", temp / "cache", *data);
    CHECK(store.bake_missions(store.stale_missions()) != 0);
    store.mount();
    int number = 0;
    for (int n = 1; n <= 40 && number == 0; ++n) {
        if (store.load_mission(n)) {
            number = n;
        }
    }
    CHECK(number != 0);
    const std::string path = skynet::missions::MissionFile::path_of(number);

    // The other data set's folder: left out.
    write_into(temp / ("mods/shock/" + path), "not a mission");
    store.mount();
    CHECK(store.load_mission(number).has_value());

    // A hand-made file of this data set: it wins over the cache's.
    write_into(temp / ("mods/skynet/" + path), "not a mission");
    store.mount();
    CHECK(!store.load_mission(number).has_value());
}

enum class StampChange { None, Stamp, ModAdded, OtherGameBaked };

// The stamp skips the check until an input changes (the data edits of the C#
// test need a copy of the data and are left out).
void stamp_skips_check_test(const GameData& data, StampChange change) {
    const Scratch temp;
    const std::string mods = temp / "mods";
    const std::vector<int> maps = {211, 213};
    BlockStore store(mods, temp / "cache", data);
    CHECK_EQ(2, store.bake(maps));
    CHECK(store.stale(false, &maps).empty());
    spoil_211(store.folder());

    std::vector<int> expected = {211};
    switch (change) {
        case StampChange::None:
            expected.clear();
            break;
        case StampChange::Stamp:
            write_text(store.stamp_path(), "another build");
            break;
        case StampChange::ModAdded:
            std::filesystem::create_directories(
                std::filesystem::path(mods) / "newmod" / "maps");
            break;
        case StampChange::OtherGameBaked:
            // Future Shock's system files are no input of SkyNET's blocks.
            for (const char* name :
                 {"shock.zip", "shock.zip.stamp", "shock.zip.tmp", "shock.pak"}) {
                write_text((std::filesystem::path(mods) / name).string(),
                           "baked");
            }
            expected.clear();
            break;
    }
    CHECK(expected == store.stale(false, &maps));
}

/// Two runs at once never share a scratch folder: a second process starts
/// std::rand at the same seed (simulated by srand(1)), so a rand-named folder
/// would be the same one, wiped by the second run under the first.
void scratch_unique_test() {
    std::srand(1);
    const Scratch first;
    write_text(first / "mine", "first");

    std::srand(1);
    const Scratch second;
    CHECK(first / "mine" != second / "mine");
    CHECK(std::filesystem::exists(first / "mine"));
}

void stamp_tests() {
    const auto data = skynet_data();
    if (!data) {
        return;
    }

    for (StampChange change : {StampChange::None, StampChange::Stamp,
                               StampChange::ModAdded,
                               StampChange::OtherGameBaked}) {
        stamp_skips_check_test(*data, change);
    }

    // A bake leaving nothing stale writes the stamp: the next start takes it.
    {
        const Scratch temp;
        const std::vector<int> maps = {211, 213};
        std::string folder;
        {
            BlockStore store(temp / "mods", temp / "cache", *data);
            const std::vector<int> stale = store.stale(false, &maps);
            CHECK_EQ(2, store.bake(stale));
            CHECK(store.bake_missions(store.stale_missions()) != 0);
            folder = store.folder();
        }
        spoil_211(folder);
        BlockStore next(temp / "mods", temp / "cache", *data);
        CHECK(next.stale(false, &maps).empty());
    }

    // The check reports progress: (0, n) first, then each map.
    {
        const Scratch temp;
        const std::vector<int> maps = {211, 213};
        BlockStore store(temp / "mods", temp / "cache", *data);
        store.bake(maps);
        std::remove(store.stamp_path().c_str());
        std::vector<std::pair<int, int>> seen;
        CHECK(store.stale(false, &maps,
                          [&](int done, int total) {
                              seen.emplace_back(done, total);
                          })
                  .empty());
        const std::vector<std::pair<int, int>> expected = {
            {0, 2}, {1, 2}, {2, 2}};
        CHECK(expected == seen);

        // Loose files in the cache, none left half written.
        CHECK(std::filesystem::exists(
            temp / "cache/skynet/maps/MAP.211.block"));
        for (const auto& entry :
             std::filesystem::recursive_directory_iterator(temp / "cache")) {
            CHECK(entry.path().extension() != ".tmp");
            CHECK(entry.path().extension() != ".zip");
        }
    }

    // A bake of one map writes only its files; a ground no block uses goes,
    // one in use stays.
    {
        const Scratch temp;
        BlockStore store(temp / "mods", temp / "cache", *data);
        CHECK_EQ(2, store.bake({210, 211}));
        const std::filesystem::path maps =
            std::filesystem::path(store.folder()) / "maps";
        std::vector<std::filesystem::path> grounds;
        for (const auto& entry :
             std::filesystem::directory_iterator(maps / "ground")) {
            grounds.push_back(entry.path());
        }
        CHECK(!grounds.empty());
        write_text((maps / "ground" / "old.ground").string(), "unused");
        const auto untouched =
            std::filesystem::last_write_time(maps / "MAP.210.block");
        CHECK_EQ(1, store.bake({211}));
        CHECK(untouched ==
              std::filesystem::last_write_time(maps / "MAP.210.block"));
        CHECK(!std::filesystem::exists(maps / "ground" / "old.ground"));
        for (const auto& ground : grounds) {
            CHECK(std::filesystem::exists(ground));
        }
    }

    // An older build's ZIPs go once the folder is baked; a lone ZIP in the
    // mods folder may be the player's.
    {
        const Scratch temp;
        for (const char* folder : {"mods", "cache"}) {
            std::filesystem::create_directories(temp / folder);
        }
        write_text(temp / "cache/skynet.zip", "old");
        write_text(temp / "cache/skynet.zip.stamp", "old");
        write_text(temp / "cache/shock.zip", "the other game's");
        write_text(temp / "mods/skynet.zip", "the player's");
        BlockStore store(temp / "mods", temp / "cache", *data);
        store.mount();
        CHECK(std::filesystem::exists(temp / "cache/skynet.zip"));
        CHECK_EQ(1, store.bake({211}));
        CHECK(!std::filesystem::exists(temp / "cache/skynet.zip"));
        CHECK(!std::filesystem::exists(temp / "cache/skynet.zip.stamp"));
        CHECK(std::filesystem::exists(temp / "cache/shock.zip"));
        CHECK(std::filesystem::exists(temp / "mods/skynet.zip"));
    }
}

}  // namespace

TEST_SUITE("world_bake") {

TEST_CASE("world_bake: flush door lifts both sides test") {
    flush_door_lifts_both_sides_test();
}

TEST_CASE("world_bake: slide into wall lifts test") {
    slide_into_wall_lifts_test();
}

TEST_CASE("world_bake: model foot test") {
    model_foot_test();
}

TEST_CASE("world_bake: indoor foot test") {
    indoor_foot_test();
}

TEST_CASE("world_bake: skynet bake test") {
    skynet_bake_test();
}

TEST_CASE("world_bake: shock bake test") {
    shock_bake_test();
}

TEST_CASE("world_bake: scratch unique test") {
    scratch_unique_test();
}

TEST_CASE("world_bake: stamp tests") {
    stamp_tests();
}

TEST_CASE("world_bake: system mod tests") {
    system_mod_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
