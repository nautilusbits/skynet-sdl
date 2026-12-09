// Port of SkyNet.Game.Tests/Enhanced/IrradianceFilesTests.cs: where a map's
// baked light is kept: the cache, keyed by game, data fingerprint, bake
// version and the map's block; none (or a bad file) is a miss that leaves the
// even ambient. (FingerprintNamesTheReleaseNotTheListing is in
// storage_tests.cpp.)

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "retroeng/render/irradiance_bake.h"
#include "retroeng/render/irradiance_volume.h"
#include "retroeng/render/lighting.h"
#include "formats/game_data.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_block.h"
#include "render/enhanced/irradiance_files.h"
#include "render/enhanced/look_lighting.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

namespace fs = std::filesystem;
using retroeng::Vec3;
using retroeng::render::IrradianceBakeSettings;
using retroeng::render::IrradianceVolume;
using skynet::formats::GameKind;
using skynet::baking::BlockInput;
using skynet::baking::MapBaker;
using skynet::baking::MapBlock;
using skynet::enhanced::IrradianceFiles;
using skynet::lights::LampLight;
using skynet::enhanced::LightPreset;
using skynet::enhanced::LookLighting;

const std::string print = "0123456789abcdef";

/// A folder of its own, removed when the test ends.
class TempDir {
public:
    TempDir() {
        std::random_device seed;
        path_ = fs::temp_directory_path() /
                ("skynet-irradiance-" + std::to_string(seed()));
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    std::string str() const { return path_.u8string(); }

private:
    fs::path path_;
};

/// A tiny bake: an empty scene under a uniform sky of `sky`.
IrradianceVolume volume(float sky) {
    IrradianceBakeSettings settings;
    settings.min = Vec3{};
    settings.max = Vec3{100, 100, 100};
    settings.spacing = 50.0f;
    settings.sky = Vec3{sky, sky, sky};
    settings.rays = 8;
    settings.bounces = 1;
    return retroeng::render::irradiance_bake::bake({}, {}, settings);
}

float light(const IrradianceVolume& v) {
    Vec3 out;
    v.sample(Vec3{50, 50, 50}, Vec3::unit_y(), out);
    return out.x;
}

MapBlock block(const std::vector<BlockInput>& inputs) {
    MapBlock b;
    b.number = 231;
    b.inputs = inputs;
    b.source_hash = MapBaker::source_hash_of(inputs);
    return b;
}

std::vector<std::uint8_t> bytes_of(const std::string& file) {
    std::ifstream in(fs::u8path(file), std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
}

void write_bytes(const std::string& file, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(fs::u8path(file), std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

void path_is_in_the_cache_keyed_by_game_and_key() {
    const std::string key = IrradianceFiles::key_of(print, "feedfacefeedface");

    CHECK_EQ((fs::path("cache") / "lighting" / "skynet" / "MAP.231" / (key + ".reiv")).u8string(),
             IrradianceFiles::path_of("cache", GameKind::SkyNet, key, 231));
    CHECK_EQ((fs::path("cache") / "lighting" / "shock" / "MAP.009" / (key + ".reiv")).u8string(),
             IrradianceFiles::path_of("cache", GameKind::FutureShock, key, 9));
}

void key_changes_with_the_data_and_the_map() {
    const std::string key = IrradianceFiles::key_of(print, "aaaaaaaaaaaaaaaa");

    CHECK_EQ(std::size_t(16), key.size());
    CHECK_EQ(key, IrradianceFiles::key_of(print, "aaaaaaaaaaaaaaaa"));
    CHECK(key != IrradianceFiles::key_of("fedcba9876543210", "aaaaaaaaaaaaaaaa"));
    CHECK(key != IrradianceFiles::key_of(print, "bbbbbbbbbbbbbbbb"));
}

void an_edited_block_has_another_hash() {
    const MapBlock b = block({BlockInput{"MAP.231", "00"}});

    CHECK_EQ(IrradianceFiles::map_hash_of(b),
             IrradianceFiles::map_hash_of(block({BlockInput{"MAP.231", "00"}})));
    CHECK(IrradianceFiles::map_hash_of(b) !=
          IrradianceFiles::map_hash_of(block({BlockInput{"MAP.231", "01"}})));
    MapBlock lit = b;
    LampLight lamp;
    lamp.position = Vec3::one();
    lamp.colour = Vec3::one();
    lamp.range = 100.0f;
    lamp.energy = 1.0f;
    lit.lamps = {lamp};
    CHECK(IrradianceFiles::map_hash_of(b) != IrradianceFiles::map_hash_of(lit));
}

void written_volume_reads_back() {
    const TempDir dir;
    const std::string file = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "aa"), 231);

    CHECK(IrradianceFiles::write(volume(0.5f), file));

    const std::shared_ptr<const IrradianceVolume> read = IrradianceFiles::read(file);
    CHECK(read != nullptr);
    if (read) {
        CHECK(std::fabs(light(*read) - 0.5f) <= 1e-2f);
    }
    CHECK(!fs::exists(fs::u8path(file + ".tmp")));
}

void no_file_or_a_bad_one_is_a_miss() {
    const TempDir dir;
    const std::string file = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "aa"), 231);
    CHECK(IrradianceFiles::read(file) == nullptr);

    fs::create_directories(fs::u8path(file).parent_path());
    const std::string text = "not a volume";
    write_bytes(file, std::vector<std::uint8_t>(text.begin(), text.end()));
    CHECK(IrradianceFiles::read(file) == nullptr);

    // The enhanced look's own light carries none.
    CHECK(LookLighting::for_preset(LightPreset::Interior, std::nullopt, 1000.0f, 1.0f)
              .irradiance == nullptr);
}

void a_new_bake_of_a_map_replaces_its_older_keys() {
    const TempDir dir;
    const std::string old = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "aa"), 231);
    const std::string other = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "aa"), 233);
    CHECK(IrradianceFiles::write(volume(0.25f), old));
    CHECK(IrradianceFiles::write(volume(0.25f), other));

    const std::string edited = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "bb"), 231);
    CHECK(IrradianceFiles::write(volume(0.5f), edited));

    // One file a map: the edited map's bake only; the other map keeps its own.
    std::vector<std::string> files;
    for (const fs::directory_entry& e :
         fs::directory_iterator(fs::u8path(edited).parent_path())) {
        files.push_back(e.path().u8string());
    }
    CHECK_EQ(std::size_t(1), files.size());
    CHECK((!files.empty() && fs::equivalent(fs::u8path(files[0]), fs::u8path(edited))));
    CHECK(fs::exists(fs::u8path(other)));
}

void legacy_folder_beside_the_game_goes_once() {
    const TempDir dir;
    const fs::path legacy = fs::u8path(dir.str()) / IrradianceFiles::folder;
    fs::create_directories(legacy / "skynet" / "cfbd571a1b412888-u");
    write_bytes((legacy / "skynet" / "cfbd571a1b412888-u" / "MAP.231.reiv").u8string(),
                {1, 2, 3});

    CHECK(IrradianceFiles::remove_legacy(dir.str()));
    CHECK(!fs::exists(legacy));
    CHECK(!IrradianceFiles::remove_legacy(dir.str()));

    // A folder holding anything but bakes is not ours to delete.
    fs::create_directories(legacy);
    write_bytes((legacy / "notes.txt").u8string(), {'m', 'i', 'n', 'e'});
    CHECK(!IrradianceFiles::remove_legacy(dir.str()));
    CHECK(fs::exists(legacy / "notes.txt"));
}

void a_file_whose_size_does_not_match_its_probes_is_a_miss() {
    const TempDir dir;
    const std::string file = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "aa"), 231);
    CHECK(IrradianceFiles::write(volume(0.5f), file));
    std::vector<std::uint8_t> bytes = bytes_of(file);

    // Cut short.
    write_bytes(file, std::vector<std::uint8_t>(bytes.begin(), bytes.end() - 1));
    CHECK(IrradianceFiles::read(file) == nullptr);

    // A header claiming a huge grid: never allocated.
    constexpr std::size_t sizes_at = 24;
    bytes[sizes_at] = 0xFF;
    bytes[sizes_at + 1] = 0xFF;
    bytes[sizes_at + 2] = 0xFF;
    bytes[sizes_at + 3] = 0x7F;
    write_bytes(file, bytes);
    CHECK(IrradianceFiles::read(file) == nullptr);

    // A grid past the game's probe budget, its length matching: never read.
    constexpr std::size_t header = 36;
    constexpr std::size_t probe = 25;
    constexpr std::int32_t sizes[] = {512, 512, 2};
    std::vector<std::uint8_t> big(bytes.begin(), bytes.begin() + header);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        for (std::size_t b = 0; b < sizeof(std::int32_t); ++b) {
            big[sizes_at + axis * sizeof(std::int32_t) + b] =
                static_cast<std::uint8_t>(sizes[axis] >> (8 * b));
        }
    }
    big.resize(header + std::size_t(512) * 512 * 2 * probe);
    write_bytes(file, big);
    CHECK(IrradianceFiles::read(file) == nullptr);
}

void a_new_bake_keeps_other_files_of_its_map() {
    const TempDir dir;
    const std::string file = IrradianceFiles::path_of(
        dir.str(), GameKind::SkyNet, IrradianceFiles::key_of(print, "aa"), 231);
    const fs::path notes = fs::u8path(file).parent_path() / "notes.txt";
    fs::create_directories(notes.parent_path());
    write_bytes(notes.u8string(), {'m', 'i', 'n', 'e'});

    CHECK(IrradianceFiles::write(volume(0.5f), file));
    CHECK(fs::exists(notes));
}

}  // namespace

TEST_SUITE("irradiance_files") {

TEST_CASE("irradiance_files: path is in the cache keyed by game and key") {
    path_is_in_the_cache_keyed_by_game_and_key();
}

TEST_CASE("irradiance_files: key changes with the data and the map") {
    key_changes_with_the_data_and_the_map();
}

TEST_CASE("irradiance_files: an edited block has another hash") {
    an_edited_block_has_another_hash();
}

TEST_CASE("irradiance_files: written volume reads back") {
    written_volume_reads_back();
}

TEST_CASE("irradiance_files: no file or a bad one is a miss") {
    no_file_or_a_bad_one_is_a_miss();
}

TEST_CASE("irradiance_files: a new bake of a map replaces its older keys") {
    a_new_bake_of_a_map_replaces_its_older_keys();
}

TEST_CASE("irradiance_files: legacy folder beside the game goes once") {
    legacy_folder_beside_the_game_goes_once();
}

TEST_CASE("irradiance_files: a file whose size does not match its probes is a miss") {
    a_file_whose_size_does_not_match_its_probes_is_a_miss();
}

TEST_CASE("irradiance_files: a new bake keeps other files of its map") {
    a_new_bake_keeps_other_files_of_its_map();
}

}  // TEST_SUITE

}  // namespace skynet_tests
