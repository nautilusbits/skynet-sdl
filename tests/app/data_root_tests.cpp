// The desktop's data folder lookup (storage::DataRoot): the order of --data,
// SKYNET_DATA, the program's folder, the remembered root and the picker, what
// a valid pick is, and that a run nobody can answer never asks.

#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include "settings/menu_settings.h"
#include "storage/data_root.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::settings::MenuSettings;
using skynet::settings::SettingsStore;
using skynet::storage::DataAsk;
using skynet::storage::DataDialogs;
using skynet::storage::DataFound;
using skynet::storage::DataLookup;
using skynet::storage::DataReply;
using skynet::storage::DataRoot;
using skynet::storage::DataSource;

/// A throw-away folder, removed when the test ends.
class Dir {
public:
    Dir() : path_(unique_temp_dir("skynet-dataroot")) {}
    ~Dir() {
        std::error_code error;
        fs::remove_all(path_, error);
    }

    Dir(const Dir&) = delete;
    Dir& operator=(const Dir&) = delete;

    std::string at(const fs::path& relative) const {
        const fs::path full = path_ / relative;
        fs::create_directories(full);
        return full.u8string();
    }

    /// <name>/<data>/MDMDMAP2.BSA: a SkyNET root.
    std::string install(const fs::path& name,
                        const char* data = "gamedata") const {
        write(name / data / "MDMDMAP2.BSA");
        return (path_ / name).u8string();
    }

    void write(const fs::path& relative) const {
        const fs::path full = path_ / relative;
        fs::create_directories(full.parent_path());
        std::ofstream(full, std::ios::binary) << "";
    }

private:
    fs::path path_;
};

/// Answers from a script; counts the questions.
class FakeDialogs : public DataDialogs {
public:
    std::deque<DataReply> replies;
    std::deque<std::optional<std::string>> picks;
    int asked = 0;
    int picked = 0;
    std::optional<std::string> last_start;

    DataReply ask(const std::string& text) override {
        (void)text;
        ++asked;
        if (replies.empty()) {
            return DataReply::Cancel;
        }
        const DataReply reply = replies.front();
        replies.pop_front();
        return reply;
    }

    std::optional<std::string> pick(
        const std::optional<std::string>& start) override {
        ++picked;
        last_start = start;
        if (picks.empty()) {
            return std::nullopt;
        }
        std::optional<std::string> path = picks.front();
        picks.pop_front();
        return path;
    }
};

bool same(const std::string& a, const fs::path& b) {
    return fs::u8path(a).lexically_normal() == b.lexically_normal();
}

fs::path data_of(const std::string& root) {
    return fs::u8path(root) / "gamedata";
}

void command_wins() {
    const Dir dir;
    FakeDialogs dialogs;
    DataLookup lookup;
    lookup.command = dir.install("cmd");
    lookup.environment = dir.install("env");
    lookup.base_dirs = {dir.install("beside")};
    lookup.remembered = dir.install("kept");
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Command);
    CHECK(same(found.data_dir, data_of(*lookup.command)));
    CHECK_EQ(0, dialogs.asked + dialogs.picked);
}

void environment_next() {
    const Dir dir;
    FakeDialogs dialogs;
    DataLookup lookup;
    lookup.environment = dir.install("env");
    lookup.base_dirs = {dir.install("beside")};
    lookup.remembered = dir.install("kept");

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Environment);
    CHECK(same(found.data_dir, data_of(*lookup.environment)));
}

void given_data_folder_itself() {
    // --data D:/SkyNET/gamedata: the data folder as before.
    const Dir dir;
    FakeDialogs dialogs;
    DataLookup lookup;
    const std::string root = dir.install("root");
    lookup.command = data_of(root).u8string();

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Command);
    CHECK(same(found.data_dir, data_of(root)));
}

void given_without_data_fails() {
    // An explicit folder that holds nothing: no fallback, no question.
    const Dir dir;
    FakeDialogs dialogs;
    DataLookup lookup;
    lookup.command = dir.at("empty");
    lookup.remembered = dir.install("kept");
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Missing);
    CHECK(found.problem.find("No game data found") != std::string::npos);
    CHECK(found.problem.find(*lookup.command) != std::string::npos);
    CHECK_EQ(0, dialogs.asked + dialogs.picked);
}

void beside_before_remembered() {
    const Dir dir;
    FakeDialogs dialogs;
    DataLookup lookup;
    const std::string beside = dir.install("beside");
    lookup.base_dirs = {beside};
    lookup.remembered = dir.install("kept");
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::BesideProgram);
    CHECK(same(found.data_dir, data_of(beside)));
}

void remembered_root_used() {
    const Dir dir;
    FakeDialogs dialogs;
    DataLookup lookup;
    lookup.base_dirs = {dir.at("nothing")};
    lookup.remembered = dir.install("kept");
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Remembered);
    CHECK(same(found.data_dir, data_of(*lookup.remembered)));
    CHECK(same(found.root, fs::u8path(*lookup.remembered)));
    CHECK_EQ(0, dialogs.asked + dialogs.picked);
}

void never_asks() {
    // Offscreen, scripted, tools: the old line and no dialog.
    const Dir dir;
    FakeDialogs dialogs;
    dialogs.replies = {DataReply::Ok};
    dialogs.picks = {dir.install("root")};
    DataLookup lookup;
    lookup.base_dirs = {dir.at("nothing")};
    lookup.remembered = dir.at("stale");
    lookup.ask = DataAsk::Never;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Missing);
    CHECK(found.problem.find("No game data found") != std::string::npos);
    CHECK_EQ(0, dialogs.asked + dialogs.picked);
}

void picks_root() {
    const Dir dir;
    FakeDialogs dialogs;
    const std::string root = dir.install(u8"SkyNET \u013e\u0161\u010d");
    dialogs.replies = {DataReply::Ok};
    dialogs.picks = {root};
    DataLookup lookup;
    lookup.base_dirs = {dir.at("nothing")};
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Picked);
    CHECK(same(found.root, fs::u8path(root)));
    CHECK(same(found.data_dir, data_of(root)));
    CHECK_EQ(1, dialogs.asked);
    CHECK_EQ(1, dialogs.picked);
}

void gamedata_itself_is_its_parent() {
    const Dir dir;
    const std::string root = dir.install("root");
    const std::optional<std::string> picked = DataRoot::root_of(data_of(root).u8string());
    CHECK((picked && same(*picked, fs::u8path(root))));

    // A DOS copy's GAMEDATA, picked with a trailing separator.
    const std::string dos = dir.install("dos", "GAMEDATA");
    const std::optional<std::string> upper =
        DataRoot::root_of((fs::u8path(dos) / "GAMEDATA").u8string() + "/");
    CHECK((upper && same(*upper, fs::u8path(dos))));
}

void shock_is_optional() {
    const Dir dir;
    const std::string both = dir.install("both");
    dir.write(fs::path("both") / "shock" / "GAMEDATA" / "MDMDMAPS.BSA");
    CHECK(DataRoot::root_of(both).has_value());
    CHECK(DataRoot::root_of(dir.install("alone")).has_value());

    // Future Shock alone is no SkyNET data.
    dir.write(fs::path("fs") / "shock" / "GAMEDATA" / "MDMDMAPS.BSA");
    CHECK(!DataRoot::root_of(dir.at("fs")).has_value());
    CHECK(!DataRoot::root_of(dir.at("empty")).has_value());
}

void wrong_pick_asks_again() {
    const Dir dir;
    FakeDialogs dialogs;
    const std::string root = dir.install("root");
    dialogs.replies = {DataReply::Ok, DataReply::Ok};
    dialogs.picks = {dir.at("wrong"), data_of(root).u8string()};
    DataLookup lookup;
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Picked);
    CHECK(same(found.root, fs::u8path(root)));
    CHECK_EQ(2, dialogs.asked);
    CHECK_EQ(2, dialogs.picked);
}

void cancel_anywhere_gives_up() {
    const Dir dir;
    DataLookup lookup;
    lookup.ask = DataAsk::IfMissing;

    // The explanation's Cancel: no picker.
    FakeDialogs first;
    first.replies = {DataReply::Cancel};
    CHECK(DataRoot::find(lookup, first).source == DataSource::Cancelled);
    CHECK_EQ(0, first.picked);

    // The picker's Cancel.
    FakeDialogs second;
    second.replies = {DataReply::Ok};
    CHECK(DataRoot::find(lookup, second).source == DataSource::Cancelled);
    CHECK_EQ(1, second.picked);

    // A wrong pick, then Cancel on "pick again?".
    FakeDialogs third;
    third.replies = {DataReply::Ok, DataReply::Cancel};
    third.picks = {dir.at("wrong")};
    CHECK(DataRoot::find(lookup, third).source == DataSource::Cancelled);
    CHECK_EQ(1, third.picked);
}

void pick_data_always_asks() {
    // --pick-data: beside and remembered skipped, the picker starts at the
    // remembered root.
    const Dir dir;
    FakeDialogs dialogs;
    const std::string other = dir.install("other");
    dialogs.replies = {DataReply::Ok};
    dialogs.picks = {other};
    DataLookup lookup;
    lookup.base_dirs = {dir.install("beside")};
    lookup.remembered = dir.install("kept");
    lookup.ask = DataAsk::Always;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Picked);
    CHECK(same(found.root, fs::u8path(other)));
    CHECK(dialogs.last_start == lookup.remembered);
}

void stale_remembered_asks() {
    const Dir dir;
    FakeDialogs dialogs;
    const std::string root = dir.install("root");
    dialogs.replies = {DataReply::Ok};
    dialogs.picks = {root};
    DataLookup lookup;
    lookup.remembered = dir.at("moved");
    lookup.ask = DataAsk::IfMissing;

    const DataFound found = DataRoot::find(lookup, dialogs);
    CHECK(found.source == DataSource::Picked);
    CHECK(dialogs.last_start == lookup.remembered);
}

void settings_keep_root() {
    const Dir dir;
    const std::string path = (fs::u8path(dir.at("user")) / SettingsStore::file_name).u8string();
    MenuSettings settings;
    settings.data_root = u8"C:/Hry/SkyNET \u013e\u0161\u010d";
    CHECK(SettingsStore::save(settings, path) == skynet::settings::SaveResult::Saved);
    CHECK_EQ(settings.data_root, SettingsStore::load(path).data_root);
    CHECK(MenuSettings().data_root.empty());
}

}  // namespace

TEST_SUITE("data_root") {

TEST_CASE("data_root: command wins") {
    command_wins();
}

TEST_CASE("data_root: environment next") {
    environment_next();
}

TEST_CASE("data_root: given data folder itself") {
    given_data_folder_itself();
}

TEST_CASE("data_root: given without data fails") {
    given_without_data_fails();
}

TEST_CASE("data_root: beside before remembered") {
    beside_before_remembered();
}

TEST_CASE("data_root: remembered root used") {
    remembered_root_used();
}

TEST_CASE("data_root: never asks") {
    never_asks();
}

TEST_CASE("data_root: picks root") {
    picks_root();
}

TEST_CASE("data_root: gamedata itself is its parent") {
    gamedata_itself_is_its_parent();
}

TEST_CASE("data_root: shock is optional") {
    shock_is_optional();
}

TEST_CASE("data_root: wrong pick asks again") {
    wrong_pick_asks_again();
}

TEST_CASE("data_root: cancel anywhere gives up") {
    cancel_anywhere_gives_up();
}

TEST_CASE("data_root: pick data always asks") {
    pick_data_always_asks();
}

TEST_CASE("data_root: stale remembered asks") {
    stale_remembered_asks();
}

TEST_CASE("data_root: settings keep root") {
    settings_keep_root();
}

}  // TEST_SUITE

}  // namespace skynet_tests
