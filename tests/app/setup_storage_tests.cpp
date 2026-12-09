// Ports SkyNet.Game.Tests/Storage/StorageTests.cs: Android's storage, the
// remembered folder, the start's plan, picked-folder paths and the moves
// between storage places.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

#include "app/storage_migration.h"
#include "settings/menu_settings.h"
#include "storage/storage_choice.h"
#include "storage/tree_paths.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::app::StorageMigration;
using skynet::settings::SettingsStore;
using skynet::storage::FolderAccess;
using skynet::storage::StorageChoice;
using skynet::storage::StorageKind;
using skynet::storage::TreePaths;

constexpr const char* primary = "/storage/emulated/0";

/// A throw-away folder, removed when the test ends.
class Dir {
public:
    Dir() : path_(unique_temp_dir("skynet-setup")) {}
    ~Dir() {
        std::error_code error;
        fs::remove_all(path_, error);
    }

    Dir(const Dir&) = delete;
    Dir& operator=(const Dir&) = delete;

    std::string at(const fs::path& relative) const {
        return (path_ / relative).u8string();
    }

    /// A desktop-like install: <name>/gamedata with the map archive.
    std::string install(const fs::path& name) const {
        const fs::path root = path_ / name;
        fs::create_directories(root / "gamedata");
        write(root / "gamedata" / "MDMDMAP2.BSA", "");
        return root.u8string();
    }

    std::string write(const fs::path& relative, const std::string& text) const {
        const fs::path full = path_ / relative;
        fs::create_directories(full.parent_path());
        std::ofstream(full, std::ios::binary) << text;
        return full.u8string();
    }

private:
    fs::path path_;
};

std::string text_of(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool same(const std::optional<std::string>& a, const std::string& b) {
    return a && fs::path(*a).lexically_normal() == fs::path(b).lexically_normal();
}

void nothing_yet_asks_for_access() {
    const Dir dir;
    const StorageChoice choice(dir.at("app"));

    CHECK(choice.plan(FolderAccess::Askable, dir.at("copy")).kind ==
          StorageKind::AskAccess);
    CHECK(choice.plan(FolderAccess::Unavailable, dir.at("copy")).kind ==
          StorageKind::CopyFlow);
}

void copy_found_at_any_depth() {
    // A picked root copied under gamedata: gamedata/gamedata.
    const Dir dir;
    const std::string copy = dir.install(fs::path("files") / "gamedata");
    const StorageChoice choice(dir.at("app"));

    const auto plan = choice.plan(FolderAccess::Askable, copy);

    CHECK(plan.kind == StorageKind::Copied);
    CHECK(same(plan.data_dir, (fs::u8path(copy) / "gamedata").u8string()));
}

void chosen_folder_plays_in_place() {
    const Dir dir;
    const std::string root = dir.install("SkyNET");
    const StorageChoice choice(dir.at("app"));
    choice.choose(root);

    const auto plan = choice.plan(FolderAccess::Granted, dir.at("copy"));

    CHECK(plan.kind == StorageKind::InPlace);
    CHECK(same(plan.data_dir, (fs::u8path(root) / "gamedata").u8string()));
    CHECK(choice.folder() == std::optional<std::string>(root));
}

void chosen_folder_lost() {
    // Without the access, then without the data: Lost until forgotten.
    const Dir dir;
    const std::string root = dir.install("SkyNET");
    const StorageChoice choice(dir.at("app"));
    choice.choose(root);

    CHECK(choice.plan(FolderAccess::Askable, dir.at("copy")).kind ==
          StorageKind::Lost);

    fs::remove_all(fs::u8path(root));
    CHECK(choice.plan(FolderAccess::Granted, dir.at("copy")).kind ==
          StorageKind::Lost);

    choice.forget();
    CHECK(!choice.folder());
    CHECK(choice.plan(FolderAccess::Askable, dir.at("copy")).kind ==
          StorageKind::AskAccess);
}

void tree_paths_resolve() {
    const auto check = [](const char* authority, const char* document,
                          std::optional<std::string> path) {
        CHECK_EQ(path, TreePaths::resolve(authority, document, primary));
    };
    const char* ext = TreePaths::external_storage;
    const char* dl = TreePaths::downloads;
    check(ext, "primary:SkyNET", "/storage/emulated/0/SkyNET");
    check(ext, "primary:", "/storage/emulated/0");
    check(ext, "home:SkyNET", "/storage/emulated/0/Documents/SkyNET");
    check(ext, "1234-ABCD:Games/SkyNET", "/storage/1234-ABCD/Games/SkyNET");
    check(dl, "raw:/storage/emulated/0/Download/SkyNET",
          "/storage/emulated/0/Download/SkyNET");
    check(dl, "msf:42", std::nullopt);
    check(dl, "raw:/storage/../data/data", std::nullopt);
    check("com.example.cloud", "primary:SkyNET", std::nullopt);
}

void tree_uri_parses() {
    const auto uri = TreePaths::parse(
        "content://com.android.externalstorage.documents/tree/"
        "primary%3AGames%2FSkyNET");
    CHECK(uri.has_value());
    if (uri) {
        CHECK_EQ(std::string(TreePaths::external_storage), uri->authority);
        CHECK_EQ(std::string("primary:Games/SkyNET"), uri->document);
    }

    // A document under the tree: the tree's own id still.
    const auto deeper = TreePaths::parse(
        "content://com.android.externalstorage.documents/tree/primary%3AA/"
        "document/primary%3AA%2Fb");
    CHECK((deeper && deeper->document == "primary:A"));

    CHECK(!TreePaths::parse("/storage/emulated/0/SkyNET"));
    CHECK(!TreePaths::parse("content://x/document/primary%3AA"));
    CHECK(!TreePaths::parse("content://x/tree/bad%zz"));
}

void primary_root_from_app_folder() {
    CHECK_EQ(std::optional<std::string>(primary),
             TreePaths::primary_root(
                 "/storage/emulated/0/Android/data/net.example/files"));
    CHECK(!TreePaths::primary_root("/data/user/0/net.example/files"));
}

void user_files_follow_newer_only() {
    const Dir dir;
    dir.write(fs::path("old") / SettingsStore::file_name, "old settings");
    dir.write(fs::path("old") / "saves" / "slot1.sav", "save 1");
    dir.write(fs::path("old") / "saves" / "shock" / "slot2.sav", "save 2");
    dir.write(fs::path("old") / "unrelated.txt", "x");
    const std::string kept =
        dir.write(fs::path("new") / "saves" / "slot1.sav", "newer save 1");
    fs::last_write_time(fs::u8path(kept), fs::file_time_type::clock::now() +
                                              std::chrono::hours(1));

    const int copied =
        StorageMigration::copy_user_files(dir.at("old"), dir.at("new"));

    CHECK_EQ(2, copied);
    CHECK_EQ(std::string("old settings"),
             text_of(dir.at(fs::path("new") / SettingsStore::file_name)));
    CHECK_EQ(std::string("newer save 1"), text_of(kept));
    CHECK(fs::exists(fs::u8path(dir.at(fs::path("new") / "saves" / "shock" /
                                       "slot2.sav"))));
    CHECK(!fs::exists(fs::u8path(dir.at(fs::path("new") / "unrelated.txt"))));
}

void move_tree_keeps_target() {
    const Dir dir;
    dir.write(fs::path("internal-mods") / "skynet.zip", "baked");
    dir.write(fs::path("internal-mods") / "hd" / "textures" / "a.png", "a");
    dir.write(fs::path("external-mods") / "hd" / "textures" / "a.png", "b");
    const std::string from = dir.at("internal-mods");
    const std::string to = dir.at("external-mods");

    const int moved = StorageMigration::move_tree(from, to);

    CHECK_EQ(1, moved);
    CHECK_EQ(std::string("baked"),
             text_of(dir.at(fs::path("external-mods") / "skynet.zip")));
    CHECK_EQ(std::string("b"), text_of(dir.at(fs::path("external-mods") / "hd" /
                                              "textures" / "a.png")));
    CHECK(!fs::exists(fs::u8path(from)));
    CHECK_EQ(0, StorageMigration::move_tree(from, to));
}

void move_tree_replaces_half_copy() {
    // A move killed mid-copy left a short target: copied again, not kept.
    const Dir dir;
    dir.write(fs::path("internal-mods") / "skynet.zip", "baked maps");
    dir.write(fs::path("external-mods") / "skynet.zip", "bak");
    const std::string to = dir.at("external-mods");

    const int moved = StorageMigration::move_tree(dir.at("internal-mods"), to);

    CHECK_EQ(1, moved);
    CHECK_EQ(std::string("baked maps"),
             text_of(dir.at(fs::path("external-mods") / "skynet.zip")));
    CHECK(!fs::exists(fs::u8path(to) / "skynet.zip.part"));
    CHECK(!fs::exists(fs::u8path(dir.at("internal-mods"))));
}

void move_tree_keeps_source_on_failure() {
    // A target that cannot be written (a folder in its place): the source stays.
    const Dir dir;
    const std::string source =
        dir.write(fs::path("internal-mods") / "skynet.zip", "baked");
    fs::create_directories(fs::u8path(dir.at(fs::path("external-mods") /
                                             "skynet.zip")));

    CHECK_THROWS(StorageMigration::move_tree(dir.at("internal-mods"),
                                             dir.at("external-mods")));
    CHECK_EQ(std::string("baked"), text_of(source));
}

void same_folder_ignores_spelling() {
    const Dir dir;
    const std::string a = dir.at("SkyNET");
    fs::create_directories(fs::u8path(a));

    CHECK(StorageMigration::same_folder(
        a + "/", dir.at(fs::path("x") / ".." / "SkyNET")));
    CHECK(!StorageMigration::same_folder(a, dir.at("other")));
}

void unfinished_copy_is_missing() {
    // A copy cut short (killed, the phone off) is no copy: copied again.
    const Dir dir;
    const std::string copy = dir.install(fs::path("files") / "gamedata");
    dir.write(fs::path("files") / "gamedata" / ".copy-running", "");
    const StorageChoice choice(dir.at("app"));

    CHECK(!StorageChoice::find_copy(copy));
    CHECK(choice.plan(FolderAccess::Askable, copy).kind == StorageKind::AskAccess);
}

void future_shock_alone_is_no_data() {
    // gamedata is required: a root or a copy with shock/GAMEDATA alone has
    // no SkyNET data (Future Shock plays from SkyNET's).
    const Dir dir;
    dir.write(fs::path("FsOnly") / "shock" / "GAMEDATA" / "MDMDMAPS.BSA", "");
    dir.write(fs::path("files") / "gamedata" / "shock" / "GAMEDATA" / "MDMDMAPS.BSA", "");
    const StorageChoice choice(dir.at("app"));

    CHECK(!StorageChoice::find_copy(dir.at(fs::path("files") / "gamedata")));

    choice.choose(dir.at("FsOnly"));
    CHECK(choice.plan(FolderAccess::Granted, dir.at("copy")).kind ==
          StorageKind::Lost);
}

void writable_probe() {
    const Dir dir;
    CHECK(StorageChoice::is_writable(dir.at("")));
    CHECK(!StorageChoice::is_writable(dir.at("missing")));
}

}  // namespace

TEST_SUITE("setup_storage") {

TEST_CASE("setup_storage: nothing yet asks for access") {
    nothing_yet_asks_for_access();
}

TEST_CASE("setup_storage: copy found at any depth") {
    copy_found_at_any_depth();
}

TEST_CASE("setup_storage: chosen folder plays in place") {
    chosen_folder_plays_in_place();
}

TEST_CASE("setup_storage: chosen folder lost") {
    chosen_folder_lost();
}

TEST_CASE("setup_storage: tree paths resolve") {
    tree_paths_resolve();
}

TEST_CASE("setup_storage: tree uri parses") {
    tree_uri_parses();
}

TEST_CASE("setup_storage: primary root from app folder") {
    primary_root_from_app_folder();
}

TEST_CASE("setup_storage: user files follow newer only") {
    user_files_follow_newer_only();
}

TEST_CASE("setup_storage: move tree keeps target") {
    move_tree_keeps_target();
}

TEST_CASE("setup_storage: move tree replaces half copy") {
    move_tree_replaces_half_copy();
}

TEST_CASE("setup_storage: move tree keeps source on failure") {
    move_tree_keeps_source_on_failure();
}

TEST_CASE("setup_storage: same folder ignores spelling") {
    same_folder_ignores_spelling();
}

TEST_CASE("setup_storage: writable probe") {
    writable_probe();
}

TEST_CASE("setup_storage: unfinished copy is missing") {
    unfinished_copy_is_missing();
}

TEST_CASE("setup_storage: future shock alone is no data") {
    future_shock_alone_is_no_data();
}

}  // TEST_SUITE

}  // namespace skynet_tests
