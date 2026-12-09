// Ports SkyNet.Game.Tests/Storage/DataVersionsTests.cs and
// Menu/DataNoticeTests.cs: the data version check (issue #20), the UNKNOWN
// GAME DATA notice, and a game folder of any letters.

#include "support/test_support.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "gameplay/campaign/save_game.h"
#include "ui/menu/data_notice.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_input.h"
#include "settings/menu_settings.h"
#include "ui/menu/menu_system.h"
#include "storage/data_versions.h"
#include "storage/known_data.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::formats::GameDataLocator;
using skynet::formats::GameKind;
using skynet::menu::DataNotice;
using skynet::menu::MenuEvents;
using skynet::menu::MenuFrame;
using skynet::menu::MenuInput;
using skynet::campaign::SaveSlots;
using skynet::settings::MenuSettings;
using skynet::settings::SaveResult;
using skynet::settings::SettingsStore;
using skynet::menu::MenuSystem;
using skynet::storage::DataCheck;
using skynet::storage::DataFile;
using skynet::storage::DataRelease;
using skynet::storage::DataVersions;
using skynet::storage::KnownData;
using Names = std::vector<std::string>;

/// A throw-away folder, removed when the test ends.
class Scratch {
public:
    Scratch() {
        static std::atomic<int> counter{0};
        char name[96];
        std::snprintf(name, sizeof(name), "skynet-storage-%d-%d",
                      static_cast<int>(std::random_device{}() & 0x7fffffff),
                      counter.fetch_add(1));
        path_ = fs::temp_directory_path() / name;
        fs::create_directories(path_);
    }
    ~Scratch() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    std::string path(const std::string& relative = "") const {
        return relative.empty() ? path_.u8string()
                                : (path_ / fs::u8path(relative)).u8string();
    }

    std::string write(const std::string& relative,
                      const std::string& text) const {
        const fs::path file = path_ / fs::u8path(relative);
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
        return file.u8string();
    }

    std::string cache() const {
        return path(std::string("cache/") + DataVersions::cache_name);
    }

    std::string data(const std::vector<std::pair<std::string, std::string>>&
                         files) const {
        for (const auto& [name, text] : files) {
            write("data/" + name, text);
        }
        fs::create_directories(path_ / "data");
        return path("data");
    }

private:
    fs::path path_;
};

std::string read_text(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

std::vector<std::string> read_lines(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        lines.push_back(line);
    }
    return lines;
}

bool contains(const Names& names, const std::string& name) {
    for (const std::string& n : names) {
        if (n == name) {
            return true;
        }
    }
    return false;
}

bool has_text(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::string test_data_folder() {
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
}

DataFile f(const std::string& name, const std::string& hash) {
    return DataFile{name, 1, hash};
}

// The sha256 of "map".
constexpr const char* map_hash =
    "60be9861750facbfad8758254a2f76c0cfe78d54459a3bc187d49b1401fcd8e8";
const std::string fake_hash(64, 'a');

// A cache line as HashCache writes it: game, name, size, write time, hash.
std::string cache_line(const std::string& game, const std::string& path,
                       const std::string& hash) {
    const fs::path file = fs::u8path(path);
    return game + "\t" + file.filename().u8string() + "\t" +
           std::to_string(fs::file_size(file)) + "\t" +
           std::to_string(DataVersions::write_ticks(path)) + "\t" + hash;
}

void owners_data_is_known() {
    const std::string dir = test_data_folder();
    if (dir.empty() || !GameDataLocator::has_data(dir)) {
        return;
    }
    Scratch s;

    const DataCheck check = DataVersions::check(dir, GameKind::SkyNet,
                                                s.cache());
    CHECK(check.known());
    bool probe = false;
    for (const DataFile& file : check.files) {
        probe = probe || file.name == GameDataLocator::probe_sky_net;
    }
    CHECK(probe);

    const auto shock = GameDataLocator::other_game_dir(dir);
    if (!shock) {
        return;
    }
    CHECK(DataVersions::check(*shock, GameKind::FutureShock, s.cache())
              .known());
}

void unknown_data_names_every_archive() {
    Scratch s;
    const std::string dir = s.data(
        {{"MDMDMAP2.BSA", "map"}, {"mdmdobjs.bsa", "objs"}, {"WLD.210", "wld"}});

    const DataCheck check = DataVersions::check(dir, GameKind::SkyNet,
                                                s.cache());

    CHECK(!check.known());
    CHECK_EQ(2u, check.files.size());
    if (check.files.size() != 2) {
        return;
    }
    CHECK_EQ(std::string("MDMDMAP2.BSA"), check.files[0].name);
    CHECK_EQ(std::string("MDMDOBJS.BSA"), check.files[1].name);
    CHECK_EQ(3, check.files[0].size);
    CHECK_EQ(std::string(map_hash), check.files[0].sha256);
    // Both changed, and the release's other six missing but the optional
    // MDMDHRES.BSA.
    CHECK_EQ(7u, check.differs.size());
    CHECK(contains(check.differs, "MDMDMAP2.BSA"));
    CHECK(contains(check.differs, "MDMDSFXS.BSA"));
}

void a_file_is_hashed_once_until_it_changes() {
    Scratch s;
    const std::string dir = s.data({{"MDMDMAP2.BSA", "aaaa"}});
    const fs::path path = fs::u8path(dir) / "MDMDMAP2.BSA";
    const std::string first =
        DataVersions::check(dir, GameKind::SkyNet, s.cache()).files[0].sha256;
    const fs::file_time_type stamp = fs::last_write_time(path);

    // Same size and time: the cached hash stands, the file is not read.
    s.write("data/MDMDMAP2.BSA", "bbbb");
    fs::last_write_time(path, stamp);
    CHECK_EQ(first, DataVersions::check(dir, GameKind::SkyNet, s.cache())
                        .files[0].sha256);

    // A new time: hashed again.
    fs::last_write_time(path, stamp + std::chrono::minutes(1));
    CHECK(first != DataVersions::check(dir, GameKind::SkyNet, s.cache())
                       .files[0].sha256);
}

void broken_or_bad_caches_are_ignored() {
    Scratch s;
    const std::string dir = s.data({{"MDMDMAP2.BSA", "map"}});
    const std::string path = dir + "/MDMDMAP2.BSA";

    s.write("cache/datahash.txt", "garbage\nmore\tgarbage\n");
    CHECK_EQ(1u, DataVersions::check(dir, GameKind::SkyNet, s.cache())
                     .files.size());

    // A hash that is not 64 lower-case hex digits is dropped.
    std::string upper_hash(64, 'A');
    for (const std::string& bad : {upper_hash, std::string("abc"),
                                   std::string(64, 'g')}) {
        s.write("cache/datahash.txt", cache_line("SkyNet", path, bad));
        CHECK_EQ(std::string(map_hash),
                 DataVersions::check(dir, GameKind::SkyNet, s.cache())
                     .files[0].sha256);
    }

    // An oversized cache file is not read.
    s.write("cache/datahash.txt", cache_line("SkyNet", path, fake_hash) +
                                      "\n" + std::string(70000, '#'));
    CHECK(fake_hash != DataVersions::check(dir, GameKind::SkyNet, s.cache())
                           .files[0].sha256);
}

void the_cache_keys_by_game_and_name_never_by_path() {
    Scratch s;
    const std::string dir = s.data({{"MDMDMAP2.BSA", "aaaa"}});
    DataVersions::check(dir, GameKind::SkyNet, s.cache());

    const std::string text = read_text(s.cache());
    CHECK(!has_text(text, s.path()));
    CHECK(text.rfind("SkyNet\tMDMDMAP2.BSA\t4\t", 0) == 0);

    // A well-formed line is taken as is.
    s.write("cache/datahash.txt",
            cache_line("SkyNet", dir + "/MDMDMAP2.BSA", fake_hash));
    CHECK_EQ(fake_hash, DataVersions::check(dir, GameKind::SkyNet, s.cache())
                            .files[0].sha256);
}

void saving_keeps_this_runs_entries_and_the_other_games() {
    Scratch s;
    const std::string dir = s.data({{"MDMDMAP2.BSA", "a"}, {"MDMDOBJS.BSA", "b"}});
    DataVersions::check(dir, GameKind::FutureShock, s.cache());
    DataVersions::check(dir, GameKind::SkyNet, s.cache());

    fs::remove(fs::u8path(dir) / "MDMDOBJS.BSA");
    DataVersions::check(dir, GameKind::SkyNet, s.cache());

    int sky = 0;
    int shock = 0;
    for (const std::string& line : read_lines(s.cache())) {
        sky += line.rfind("SkyNet\t", 0) == 0 ? 1 : 0;
        shock += line.rfind("FutureShock\t", 0) == 0 ? 1 : 0;
    }
    CHECK_EQ(1, sky);
    CHECK_EQ(2, shock);
}

void oversized_and_surplus_archives_are_skipped() {
    // MDMD00..MDMD30, then MDMDBIG (too large) fill the cap; MDMDZZ is one
    // over it.
    Scratch s;
    std::vector<std::pair<std::string, std::string>> files;
    for (int i = 0; i < DataVersions::max_archives - 1; ++i) {
        char name[16];
        std::snprintf(name, sizeof(name), "MDMD%02d.BSA", i);
        files.emplace_back(name, "x");
    }
    files.emplace_back("MDMDZZ.BSA", "z");
    const std::string dir = s.data(files);
    {
        std::ofstream(fs::u8path(dir) / "MDMDBIG.BSA");
    }
    fs::resize_file(fs::u8path(dir) / "MDMDBIG.BSA",
                    static_cast<std::uintmax_t>(DataVersions::max_archive_size +
                                                1));

    const DataCheck check = DataVersions::check(dir, GameKind::SkyNet,
                                                s.cache());

    CHECK_EQ(static_cast<std::size_t>(DataVersions::max_archives - 1),
             check.files.size());
    CHECK((check.skipped == Names{"MDMDBIG.BSA", "MDMDZZ.BSA"}));
    CHECK(contains(check.differs, "MDMDBIG.BSA"));
    CHECK(contains(check.differs, "MDMDZZ.BSA"));
}

void differs_names_the_nearest_release() {
    const DataRelease near{f("A.BSA", "1"), f("B.BSA", "2"), f("C.BSA", "3")};
    const DataRelease far{f("A.BSA", "9"), f("B.BSA", "9"), f("C.BSA", "9")};
    const std::vector<DataFile> found{f("A.BSA", "1"), f("B.BSA", "x"),
                                      f("D.BSA", "4")};

    CHECK((DataVersions::differs(found, {far, near}) ==
           Names{"B.BSA", "C.BSA", "D.BSA"}));
    CHECK(DataVersions::differs(near, {far, near}).empty());
    CHECK((DataVersions::differs(near, {}) == Names{"A.BSA", "B.BSA", "C.BSA"}));

    // MDMDHRES.BSA (the 640 x 480 HUD art) is optional.
    const DataRelease release{f("MDMDMAP2.BSA", "1"), f("MDMDHRES.BSA", "2")};
    CHECK(DataVersions::differs({f("MDMDMAP2.BSA", "1")}, {release}).empty());
    CHECK((DataVersions::differs({f("MDMDMAP2.BSA", "1"), f("MDMDHRES.BSA", "x")},
                                 {release}) == Names{"MDMDHRES.BSA"}));
}

// A known release of game with one archive swapped for the player's.
std::vector<DataFile> swapped(GameKind game, const DataFile& file) {
    std::vector<DataFile> files = KnownData::of(game)[0];
    for (DataFile& d : files) {
        if (d.name == file.name) {
            d = file;
        }
    }
    return files;
}

void the_players_releases_are_known() {
    // Players' archives, from their logs (#41, #42).
    const DataFile sky_images{"MDMDIMGS.BSA", 5424890,
        "590aa45d52b272b50c732ec809b8484603e9c83a78d09b1f765c39ca6341a878"};
    const DataFile shock_briefs{"MDMDBRIF.BSA", 171857,
        "1ace67ac45bf487c78c62826cc8f87573b3df54f28306613fcb55fa35c6d3a44"};
    const DataFile shock_briefs_b{"MDMDBRIF.BSA", 171857,
        "f8c28ee2793d828def715377334d3f5c66e2821661ffb7e900423312d5af7298"};

    CHECK(DataVersions::differs(swapped(GameKind::SkyNet, sky_images),
                                KnownData::of(GameKind::SkyNet))
              .empty());
    CHECK(DataVersions::differs(swapped(GameKind::FutureShock, shock_briefs),
                                KnownData::of(GameKind::FutureShock))
              .empty());
    CHECK(DataVersions::differs(swapped(GameKind::FutureShock, shock_briefs_b),
                                KnownData::of(GameKind::FutureShock))
              .empty());
    CHECK(KnownData::of(GameKind::None).empty());
}

void fingerprint_names_the_release_not_the_listing() {
    const std::vector<DataFile> files{{"MDMDMAP2.BSA", 1, "aa"},
                                      {"MDMDOBJS.BSA", 2, "bb"}};
    const std::string print = DataVersions::fingerprint(files);

    CHECK_EQ(static_cast<std::size_t>(DataVersions::fingerprint_length),
             print.size());
    CHECK_EQ(print, DataVersions::fingerprint(
                        {files[1], files[0], {"MDMDHRES.BSA", 3, "cc"}}));
    CHECK(print != DataVersions::fingerprint(
                       {files[0], {"MDMDOBJS.BSA", 2, "bc"}}));
}

// --- A game folder of any letters ---------------------------------------------

void any_letters_in_the_folder() {
    // Paths are UTF-8, whatever the system's code page.
    Scratch s;
    const fs::path folder = fs::u8path(s.path(u8"žľab ťaž 東"));
    fs::create_directories(folder);

    const std::string settings = (folder / "settings.json").u8string();
    CHECK(SettingsStore::save(MenuSettings{}, settings) == SaveResult::Saved);
    CHECK(fs::exists(folder / "settings.json"));
    CHECK(SettingsStore::is_own_or_absent(settings));
    CHECK(SettingsStore::has_detail(settings));

    const SaveSlots slots(folder.u8string());
    CHECK_EQ(slots.path_of(3), (folder / "slot3.sav").u8string());
    std::ofstream(folder / "slot3.sav") << "x";
    std::string reason;
    try {
        slots.read(3);
    } catch (const std::exception& error) {
        reason = error.what();
    }
    // Found and read: no save, but not an empty slot either.
    CHECK((!reason.empty() && !has_text(reason, "empty") &&
           !has_text(reason, "cannot open")));
}

// --- DataNotice --------------------------------------------------------------

DataCheck shock_check() {
    DataCheck check;
    check.game = GameKind::FutureShock;
    check.files = {{"MDMDMAPS.BSA", 1, "a"}, {"MDMDOBJS.BSA", 1, "b"}};
    check.differs = {"MDMDMAPS.BSA", "MDMDOBJS.BSA"};
    return check;
}

MenuInput accept() {
    MenuInput input;
    input.accept = true;
    return input;
}

void data_notice_texts() {
    const std::string text = DataNotice::text({shock_check()});
    CHECK(has_text(text, "FUTURE SHOCK"));
    CHECK(has_text(text, "MDMDMAPS.BSA, MDMDOBJS.BSA DIFFER)"));

    // A long list is cut short.
    DataCheck sky;
    sky.game = GameKind::SkyNet;
    sky.differs = {"A.BSA", "B.BSA", "C.BSA", "D.BSA", "E.BSA", "F.BSA"};
    const std::string cut = DataNotice::text({sky});
    CHECK(has_text(cut, "SKYNET"));
    CHECK(has_text(cut, "A.BSA, B.BSA, C.BSA, D.BSA AND 2 MORE"));

    // Other data, another key.
    DataCheck other = shock_check();
    other.files = {{"MDMDMAPS.BSA", 1, "c"}};
    CHECK_EQ(std::size_t{16}, DataNotice::key({shock_check()}).size());
    CHECK(DataNotice::key({shock_check()}) != DataNotice::key({other}));
}

void data_notice_buttons() {
    const MenuFrame frame(1280, 800);
    MenuSettings settings;
    MenuEvents actions;
    bool quit = false;
    actions.on_quit = [&quit] { quit = true; };
    std::string ignored;

    // CONTINUE plays on.
    {
        MenuSystem menu(actions, settings);
        menu.open_title();
        menu.push(new DataNotice({shock_check()}, nullptr));
        CHECK_EQ(std::string("data"), menu.current()->name());
        CHECK_EQ(std::string("continue"), menu.current()->highlighted()->id());
        menu.update(accept(), frame);
        CHECK_EQ(std::string("title"), menu.current()->name());
    }

    // QUIT quits.
    {
        MenuSystem menu(actions, settings);
        menu.open_title();
        menu.push(new DataNotice({shock_check()}, nullptr));
        menu.current()->select("quit");
        menu.update(accept(), frame);
        CHECK(quit);
    }

    // IGNORE keeps the data's key.
    {
        MenuSystem menu(actions, settings);
        menu.open_title();
        menu.push(new DataNotice({shock_check()},
                                 [&ignored](const std::string& key) {
                                     ignored = key;
                                 }));
        menu.current()->select("ignore");
        menu.update(accept(), frame);
        CHECK_EQ(std::string("title"), menu.current()->name());
        CHECK_EQ(DataNotice::key({shock_check()}), ignored);
    }
}

}  // namespace

TEST_SUITE("storage") {

TEST_CASE("storage: owners data is known") {
    owners_data_is_known();
}

TEST_CASE("storage: unknown data names every archive") {
    unknown_data_names_every_archive();
}

TEST_CASE("storage: a file is hashed once until it changes") {
    a_file_is_hashed_once_until_it_changes();
}

TEST_CASE("storage: broken or bad caches are ignored") {
    broken_or_bad_caches_are_ignored();
}

TEST_CASE("storage: the cache keys by game and name never by path") {
    the_cache_keys_by_game_and_name_never_by_path();
}

TEST_CASE("storage: saving keeps this runs entries and the other games") {
    saving_keeps_this_runs_entries_and_the_other_games();
}

TEST_CASE("storage: oversized and surplus archives are skipped") {
    oversized_and_surplus_archives_are_skipped();
}

TEST_CASE("storage: differs names the nearest release") {
    differs_names_the_nearest_release();
}

TEST_CASE("storage: the players releases are known") {
    the_players_releases_are_known();
}

TEST_CASE("storage: fingerprint names the release not the listing") {
    fingerprint_names_the_release_not_the_listing();
}

TEST_CASE("storage: any letters in the folder") {
    any_letters_in_the_folder();
}

TEST_CASE("storage: data notice texts") {
    data_notice_texts();
}

TEST_CASE("storage: data notice buttons") {
    data_notice_buttons();
}

}  // TEST_SUITE

}  // namespace skynet_tests
