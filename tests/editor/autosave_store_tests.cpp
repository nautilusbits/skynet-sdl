// The autosaves on disk: names, rotation, atomic copies and what is offered
// back at the next start.

#include "support/test_support.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "editor/autosave_store.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::editor::AutosaveStore;

constexpr const char* doc = "MyMod-skynet-m01";
constexpr const char* layer = "maps/inst1.layer.json";

void put(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

/// A fill writing `text` as the layer file.
std::function<void(const std::string&)> fill_with(const std::string& text) {
    return [text](const std::string& folder) {
        put(fs::u8path(folder) / layer, text);
    };
}

std::string stamp(int n) {
    return "20261207-1945" + std::string(n < 10 ? "0" : "") + std::to_string(n);
}

void names_are_file_safe() {
    const std::string name =
        AutosaveStore::doc_name("My Mod", "C:/mods/My Mod", "skynet m1/x");
    CHECK(name.rfind("My_Mod-", 0) == 0);
    CHECK(name.size() > std::string("My_Mod-skynet_m1_x").size());
    CHECK(name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOP"
                                 "QRSTUVWXYZ0123456789-_") == std::string::npos);
    CHECK(AutosaveStore::doc_name("", "", "skynet-m01").rfind("unsaved-", 0) ==
          0);

    // Mods whose names read the same, and a mod called "unsaved", keep their
    // own folders: the mod folder's path is in the name.
    CHECK(AutosaveStore::doc_name("My Mod", "C:/mods/My Mod", "skynet-m01") !=
          AutosaveStore::doc_name("My_Mod", "C:/mods/My_Mod", "skynet-m01"));
    CHECK(AutosaveStore::doc_name("unsaved", "C:/mods/unsaved", "skynet-m01") !=
          AutosaveStore::doc_name("", "", "skynet-m01"));
    CHECK_EQ(AutosaveStore::doc_name("My Mod", "C:/mods/My Mod", "skynet-m01"),
             AutosaveStore::doc_name("My Mod", "C:/mods/My Mod", "skynet-m01"));

    // Fixed width, so the names sort as the times do.
    const std::string now =
        AutosaveStore::stamp_of(std::chrono::system_clock::now());
    CHECK_EQ(now.size(), std::string("20261207-194501").size());
    CHECK_EQ(now[8], '-');
}

void keeps_the_last_five() {
    const fs::path root = unique_temp_dir("autosave_keep");
    AutosaveStore store(root.u8string());
    std::string error;
    for (int i = 0; i < 7; ++i) {
        const std::optional<std::string> written =
            store.write(doc, stamp(i), fill_with("edit " + std::to_string(i)),
                        error);
        REQUIRE(written.has_value());
        CHECK(fs::exists(fs::u8path(*written) / layer));
    }

    const std::vector<std::string> kept = store.list(doc);
    REQUIRE_EQ(kept.size(), std::size_t{AutosaveStore::keep_count});
    CHECK_EQ(fs::u8path(kept.front()).filename().u8string(), stamp(2));
    CHECK_EQ(fs::u8path(kept.back()).filename().u8string(), stamp(6));

    std::error_code ignored;
    fs::remove_all(root, ignored);
}

void drops_a_copy_equal_to_the_newest() {
    const fs::path root = unique_temp_dir("autosave_same");
    AutosaveStore store(root.u8string());
    std::string error;
    REQUIRE(store.write(doc, stamp(1), fill_with("a"), error));
    CHECK(!store.write(doc, stamp(2), fill_with("a"), error));
    CHECK(error.empty());
    CHECK_EQ(store.list(doc).size(), std::size_t{1});
    CHECK(store.write(doc, stamp(3), fill_with("b"), error));

    // A copy's mod.json names its own folder (EditDocument::write_copy): no
    // difference in what it holds.
    const auto named = [](const std::string& folder) {
        put(fs::u8path(folder) / layer, "b");
        put(fs::u8path(folder) / "mod.json",
            fs::u8path(folder).filename().u8string());
    };
    CHECK(store.write(doc, stamp(4), named, error));
    CHECK(!store.write(doc, stamp(5), named, error));

    std::error_code ignored;
    fs::remove_all(root, ignored);
}

void a_failed_fill_leaves_nothing() {
    const fs::path root = unique_temp_dir("autosave_fail");
    AutosaveStore store(root.u8string());
    std::string error;
    const auto failing = [](const std::string& folder) {
        put(fs::u8path(folder) / layer, "half");
        throw std::runtime_error("disk full");
    };
    CHECK(!store.write(doc, stamp(1), failing, error));
    CHECK_EQ(error, "disk full");
    CHECK(store.list(doc).empty());
    CHECK(!fs::exists(root / doc / (stamp(1) + AutosaveStore::part_suffix)));

    // A .part a crash left is no autosave.
    fs::create_directories(root / doc / (stamp(2) + AutosaveStore::part_suffix));
    CHECK(store.list(doc).empty());

    std::error_code ignored;
    fs::remove_all(root, ignored);
}

void offers_only_a_newer_copy() {
    const fs::path root = unique_temp_dir("autosave_newer");
    const fs::path mod = unique_temp_dir("autosave_mod");
    AutosaveStore store(root.u8string());
    std::string error;
    const std::optional<std::string> copy =
        store.write(doc, stamp(1), fill_with("edit"), error);
    REQUIRE(copy.has_value());

    // The mod has none of its files: the copy is newer.
    CHECK_EQ(store.newer(doc, mod.u8string(), stamp(9)), copy);
    // This run's own copies are not offered.
    CHECK(!store.newer(doc, mod.u8string(), stamp(1)));

    // Saved after the copy: nothing to offer.
    put(mod / layer, "saved");
    fs::last_write_time(mod / layer, fs::last_write_time(fs::u8path(*copy) /
                                                         layer) +
                                         std::chrono::seconds(10));
    CHECK(!store.newer(doc, mod.u8string(), stamp(9)));

    // Saved before it: the copy is offered.
    fs::last_write_time(mod / layer, fs::last_write_time(fs::u8path(*copy) /
                                                         layer) -
                                         std::chrono::seconds(10));
    CHECK_EQ(store.newer(doc, mod.u8string(), stamp(9)), copy);

    // No mod folder (never saved): any earlier copy is newer.
    CHECK_EQ(store.newer(doc, "", stamp(9)), copy);

    store.remove(doc);
    CHECK(store.list(doc).empty());

    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::remove_all(mod, ignored);
}

// Save and Discard take this run's copies only: an earlier run's (a crash's)
// stays until it is restored or deleted on purpose.
void removes_this_runs_copies() {
    const fs::path root = unique_temp_dir("autosave_since");
    AutosaveStore store(root.u8string());
    std::string error;
    REQUIRE(store.write(doc, stamp(1), fill_with("crash"), error));
    REQUIRE(store.write(doc, stamp(5), fill_with("run a"), error));
    REQUIRE(store.write(doc, stamp(6), fill_with("run b"), error));

    store.remove_since(doc, stamp(5));
    const std::vector<std::string> kept = store.list(doc);
    REQUIRE_EQ(kept.size(), std::size_t{1});
    CHECK_EQ(fs::u8path(kept.front()).filename().u8string(), stamp(1));

    std::error_code ignored;
    fs::remove_all(root, ignored);
}

// A link inside an autosave folder is removed, not followed: what it points
// at stays.
void removal_does_not_follow_links() {
    const fs::path root = unique_temp_dir("autosave_link");
    const fs::path outside = unique_temp_dir("autosave_outside");
    put(outside / "keep.txt", "keep");
    AutosaveStore store(root.u8string());
    std::string error;
    const std::optional<std::string> copy =
        store.write(doc, stamp(1), fill_with("a"), error);
    REQUIRE(copy.has_value());

    std::error_code made;
    fs::create_directory_symlink(outside, fs::u8path(*copy) / "link", made);
    if (made) {
        MESSAGE("no symlink made here (" << made.message() << "): skipped");
    } else {
        store.remove(doc);
        CHECK(store.list(doc).empty());
        CHECK(fs::exists(outside / "keep.txt"));
    }

    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::remove_all(outside, ignored);
}

}  // namespace

TEST_SUITE("autosave_store") {

TEST_CASE("autosave_store: Save and Discard remove only this run's copies") {
    removes_this_runs_copies();
}

TEST_CASE("autosave_store: removing does not follow links") {
    removal_does_not_follow_links();
}

TEST_CASE("autosave_store: names are file safe and sort by time") {
    names_are_file_safe();
}

TEST_CASE("autosave_store: the last five copies are kept") {
    keeps_the_last_five();
}

TEST_CASE("autosave_store: a copy equal to the newest is dropped") {
    drops_a_copy_equal_to_the_newest();
}

TEST_CASE("autosave_store: a failed write leaves no autosave") {
    a_failed_fill_leaves_nothing();
}

TEST_CASE("autosave_store: only a copy newer than the mod is offered") {
    offers_only_a_newer_copy();
}

}  // TEST_SUITE

}  // namespace skynet_tests
