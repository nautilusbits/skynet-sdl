#include "support/test_support.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "retroeng/core/file_io.h"
#include "formats/game_data.h"

namespace skynet_tests {

using skynet::formats::BsaVariant;
using skynet::formats::GameData;
using skynet::formats::GameDataLocator;
using skynet::formats::GameKind;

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
        std::snprintf(suffix, sizeof(suffix), "skynet-formats-tests-%d-%d",
                      static_cast<int>(std::random_device{}() &
                                       0x7fffffff),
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

std::string make_dir(const std::string& root, const std::string& sub,
                     const std::vector<std::string>& files) {
    const std::string dir =
        retroeng::full_path(retroeng::path_join(root, sub));
    retroeng::create_directories(dir);
    for (const std::string& file : files) {
        retroeng::FileWriter writer(retroeng::path_join(dir, file));
        writer.close();
    }
    return dir;
}

char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

/// Same folder: separators normalised, and letter case ignored (a
/// case-insensitive file system finds gamedata as GAMEDATA).
bool paths_equal(const std::string& expected, const std::string& actual) {
    const std::string left = retroeng::full_path(expected);
    const std::string right = retroeng::full_path(actual);
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        char a = left[i] == '/' ? '\\' : lower_ascii(left[i]);
        char b = right[i] == '/' ? '\\' : lower_ascii(right[i]);
        if (a != b) {
            return false;
        }
    }
    return true;
}

void same(const std::string& expected, const std::string& actual) {
    CHECK(paths_equal(expected, actual));
}

void same(const std::string& expected,
          const std::optional<std::string>& actual) {
    CHECK(actual.has_value());
    if (!actual) {
        return;
    }
    same(expected, *actual);
}

void finds_files_whatever_their_case() {
    const TempDir root;
    const std::string d =
        make_dir(root.path(), "lower", {"mdmdmap2.bsa", "texture.044"});
    CHECK_EQ(GameKind::SkyNet, GameDataLocator::game_of(d));
    const auto found = GameDataLocator::find_file(d, "TEXTURE.044");
    CHECK(found.has_value());
    if (found) {
        CHECK_EQ(std::string("texture.044"),
                 retroeng::path_file_name(*found));
    }
    CHECK(!GameDataLocator::find_file(d, "TEXTURE.045").has_value());
}

void tells_the_games_apart() {
    const TempDir root;
    const std::string sky =
        make_dir(root.path(), "sky/gamedata", {"MDMDMAP2.BSA"});
    const std::string fs = make_dir(root.path(), "sky/shock/GAMEDATA",
                                    {"MDMDMAPS.BSA"});
    CHECK_EQ(BsaVariant::SkyNetFull, GameDataLocator::variant_for(sky));
    CHECK_EQ(BsaVariant::FutureShockFull,
             GameDataLocator::variant_for(fs));
    CHECK_EQ(GameKind::None, GameDataLocator::game_of(root.path()));

    const auto data = GameData::open(fs);
    CHECK(data != nullptr);
    if (data) {
        CHECK_EQ(std::string("MDMDMAPS.BSA"), data->map_archive());
        CHECK_EQ(GameKind::FutureShock, data->game());
    }
}

void locate_order_explicit_remembered_then_beside_the_exe() {
    const TempDir root;
    const std::string a =
        make_dir(root.path(), "a/gamedata", {"MDMDMAP2.BSA"});
    const std::string b =
        make_dir(root.path(), "b/GAMEDATA", {"MDMDMAP2.BSA"});
    const std::string exe = make_dir(root.path(), "b/bin", {});

    same(a, GameDataLocator::locate(a, b, {exe}));
    same(b, GameDataLocator::locate(
                retroeng::path_join(root.path(), "nothing"), b, {exe}));
    same(b, GameDataLocator::locate(std::nullopt, std::nullopt, {exe}));
    CHECK(!GameDataLocator::locate(std::nullopt, std::nullopt,
                                   {root.path()})
               .has_value());
}

void resolve_accepts_the_install_root() {
    const TempDir root;
    const std::string data =
        make_dir(root.path(), "inst/gamedata", {"MDMDMAP2.BSA"});
    same(data, GameDataLocator::resolve_data_dir(
                   retroeng::path_join(root.path(), "inst") + "/"));

    const std::string fs = make_dir(root.path(), "fsonly/shock/GAMEDATA",
                                    {"MDMDMAPS.BSA"});
    same(fs, GameDataLocator::resolve_data_dir(
                 retroeng::path_join(root.path(), "fsonly")));
}

void future_shock_found_in_shock_itself() {
    // Future Shock's archives straight in shock/ (no GAMEDATA under it).
    const TempDir root;
    const std::string sky =
        make_dir(root.path(), "game/gamedata", {"MDMDMAP2.BSA"});
    const std::string fs =
        make_dir(root.path(), "game/shock", {"MDMDMAPS.BSA"});
    same(fs, GameDataLocator::other_game_dir(sky));
    same(sky, GameDataLocator::other_game_dir(fs));
}

void future_shock_borrows_skynets_front_end_and_hires_set() {
    const TempDir root;
    const std::string sky =
        make_dir(root.path(), "game/gamedata",
                 {"MDMDMAP2.BSA", "MDMDHRES.BSA", "MDMDIMGS.BSA",
                  "FONT0001.FNT"});
    const std::string fs =
        make_dir(root.path(), "game/shock/GAMEDATA",
                 {"MDMDMAPS.BSA", "MDMDIMGS.BSA", "FONT0001.FNT"});
    same(fs, GameDataLocator::other_game_dir(sky));
    same(sky, GameDataLocator::other_game_dir(fs));

    const auto data = GameData::open(fs);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }
    same(sky, data->sky_net_dir());

    const auto [hres, hkey] = data->hires_archive();
    same(retroeng::path_join(sky, "MDMDHRES.BSA"), hres);
    CHECK_EQ(BsaVariant::SkyNetFull, hkey);

    const auto [imgs, ikey] = data->front_archive("MDMDIMGS.BSA");
    same(retroeng::path_join(sky, "MDMDIMGS.BSA"), imgs);
    CHECK_EQ(BsaVariant::SkyNetFull, ikey);

    same(retroeng::path_join(sky, "FONT0001.FNT"),
         data->front_path("FONT0001.FNT"));

    // Without SkyNET beside it, Future Shock uses its own copies.
    const std::string alone =
        make_dir(root.path(), "alone/GAMEDATA", {"MDMDMAPS.BSA"});
    const auto lonely = GameData::open(alone);
    CHECK(lonely != nullptr);
    if (lonely) {
        CHECK(!lonely->sky_net_dir().has_value());
        const auto [own_hres, own_key] = lonely->hires_archive();
        same(retroeng::path_join(alone, "MDMDHRES.BSA"), own_hres);
        CHECK_EQ(BsaVariant::FutureShockFull, own_key);
    }

    // SkyNET always reads its own.
    const auto own = GameData::open(sky);
    CHECK(own != nullptr);
    if (own) {
        const auto [own_hres, own_key] = own->hires_archive();
        same(retroeng::path_join(sky, "MDMDHRES.BSA"), own_hres);
        CHECK_EQ(BsaVariant::SkyNetFull, own_key);
    }
}

}  // namespace

TEST_SUITE("game_data_locator") {

TEST_CASE("game_data_locator: finds files whatever their case") {
    finds_files_whatever_their_case();
}

TEST_CASE("game_data_locator: tells the games apart") {
    tells_the_games_apart();
}

TEST_CASE("game_data_locator: locate order explicit remembered then beside the exe") {
    locate_order_explicit_remembered_then_beside_the_exe();
}

TEST_CASE("game_data_locator: resolve accepts the install root") {
    resolve_accepts_the_install_root();
}

TEST_CASE("game_data_locator: future shock found in shock itself") {
    future_shock_found_in_shock_itself();
}

TEST_CASE("game_data_locator: future shock borrows skynets front end and hires set") {
    future_shock_borrows_skynets_front_end_and_hires_set();
}

}  // TEST_SUITE

}  // namespace skynet_tests
