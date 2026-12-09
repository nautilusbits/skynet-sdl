// Android's start-up setup (DataSetup.cs's flow) on the desktop: a fake
// SetupUi answers the dialogs, path trees stand in for SAF picks.

#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/data_setup.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::app::Answer;
using skynet::app::DataSetup;
using skynet::app::GameFiles;
using skynet::app::Prompt;
using skynet::app::SetupMode;
using skynet::app::SetupPlaces;
using skynet::app::SetupUi;
using skynet::storage::FolderAccess;
using retroeng::platform::PickedTree;
using Titles = std::vector<std::string>;

/// The user, scripted: answers, picks and list choices in order.
class FakeUi final : public SetupUi {
public:
    FolderAccess granted = FolderAccess::Unavailable;
    bool grants = true;
    std::deque<Answer> answers;
    std::deque<std::string> picks;  ///< "" backs out
    std::deque<int> choices;
    Titles asked, told;
    std::vector<std::string> asked_texts;

    Answer ask(const Prompt& prompt, const std::string&, const std::string&) override {
        asked.push_back(prompt.title);
        asked_texts.push_back(prompt.text);
        if (answers.empty()) {
            return Answer::No;
        }
        const Answer answer = answers.front();
        answers.pop_front();
        return answer;
    }

    void tell(const Prompt& prompt) override { told.push_back(prompt.title); }

    int choose(const std::string&, const std::vector<std::string>&,
               const std::string&) override {
        if (choices.empty()) {
            return -1;
        }
        const int choice = choices.front();
        choices.pop_front();
        return choice;
    }

    void progress(const std::string&, const std::string&, int, int) override {}
    void progress_done() override {}

    FolderAccess access() override { return granted; }

    bool request_access() override {
        if (grants) {
            granted = FolderAccess::Granted;
        }
        return grants;
    }

    std::unique_ptr<PickedTree> pick() override {
        if (picks.empty() || picks.front().empty()) {
            if (!picks.empty()) {
                picks.pop_front();
            }
            return nullptr;
        }
        const std::string path = picks.front();
        picks.pop_front();
        return PickedTree::reopen(path);
    }
};

/// A phone: the app's folders and the user's SkyNET folder on its storage.
class Phone {
public:
    Phone() : root_(unique_temp_dir("skynet-data-setup")) {
        write("SkyNET/gamedata/MDMDMAP2.BSA", "maps");
        write("SkyNET/gamedata/MAP.210", "map");
        write("SkyNET/mods/hd/a.png", "a");
        write("SkyNET/mods/skynet.zip", "system");
    }
    ~Phone() {
        std::error_code error;
        fs::remove_all(root_, error);
    }

    Phone(const Phone&) = delete;
    Phone& operator=(const Phone&) = delete;

    SetupPlaces places() const {
        return {at("internal"), at("external"), "/storage/emulated/0"};
    }

    std::string at(const std::string& relative) const {
        return (root_ / fs::u8path(relative)).u8string();
    }

    bool has(const std::string& relative) const {
        return fs::exists(root_ / fs::u8path(relative));
    }

    void write(const std::string& relative, const std::string& text) const {
        const fs::path file = root_ / fs::u8path(relative);
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }

    void remove(const std::string& relative) const {
        fs::remove_all(root_ / fs::u8path(relative));
    }

private:
    fs::path root_;
};

bool same(const std::string& a, const std::string& b) {
    return fs::u8path(a).lexically_normal() == fs::u8path(b).lexically_normal();
}

std::optional<GameFiles> run(FakeUi& ui, const Phone& phone,
                             SetupMode mode = SetupMode::Start) {
    DataSetup setup(ui, phone.places());
    return setup.get(mode);
}

void fresh_start_copies() {
    // A store build: no access to ask for, the picked folder is copied.
    const Phone phone;
    FakeUi ui;
    ui.answers = {Answer::Yes};
    ui.picks = {phone.at("SkyNET")};

    const std::optional<GameFiles> files = run(ui, phone);

    CHECK(files.has_value());
    if (files) {
        CHECK(same(phone.at("external/gamedata/gamedata"), files->data_dir));
        CHECK(same(phone.at("external"), files->user_root));
    }
    CHECK(ui.asked == Titles{"Copy the game"});
    CHECK(ui.told.empty());
    CHECK(phone.has("external/gamedata/gamedata/MAP.210"));
    CHECK(!phone.has("external/gamedata/mods"));
    CHECK(phone.has("external/mods/hd/a.png"));
    CHECK(!phone.has("external/mods/skynet.zip"));
    CHECK(!phone.has("external/gamedata/.copy-running"));
}

void next_start_syncs_mods() {
    // The copy plays without a dialog; the mods follow the picked folder,
    // the phone's own mod stays.
    const Phone phone;
    FakeUi first;
    first.answers = {Answer::Yes};
    first.picks = {phone.at("SkyNET")};
    run(first, phone);
    phone.remove("SkyNET/mods/hd/a.png");
    phone.write("SkyNET/mods/hd/b.png", "b");
    phone.write("external/mods/mine/x.txt", "mine");

    FakeUi ui;
    const std::optional<GameFiles> files = run(ui, phone);

    CHECK(files.has_value());
    CHECK((ui.asked.empty() && ui.told.empty()));
    CHECK(!phone.has("external/mods/hd/a.png"));
    CHECK(phone.has("external/mods/hd/b.png"));
    CHECK(phone.has("external/mods/mine/x.txt"));
}

void no_data_asks_again() {
    const Phone phone;
    phone.write("Other/readme.txt", "x");
    FakeUi ui;
    ui.answers = {Answer::Yes, Answer::No};
    ui.picks = {phone.at("Other")};

    CHECK(!run(ui, phone));
    CHECK(ui.asked == (Titles{"Copy the game", "Not a SkyNET folder"}));
    CHECK(!phone.has("external/gamedata/readme.txt"));
}

void access_plays_in_place() {
    // Allowed: the picked folder is remembered and played where it is.
    const Phone phone;
    FakeUi ui;
    ui.granted = FolderAccess::Askable;
    ui.answers = {Answer::Yes, Answer::Yes};
    ui.picks = {phone.at("SkyNET")};

    const std::optional<GameFiles> files = run(ui, phone);

    CHECK(files.has_value());
    if (files) {
        CHECK(same(phone.at("SkyNET/gamedata"), files->data_dir));
        CHECK(same(phone.at("SkyNET"), files->user_root));
    }
    CHECK(ui.asked == (Titles{"Play from your SkyNET folder?", "Pick your SkyNET folder"}));
    CHECK(!phone.has("external/gamedata"));

    FakeUi again;
    again.granted = FolderAccess::Granted;
    CHECK(run(again, phone).has_value());
    CHECK((again.asked.empty() && again.told.empty()));
}

void granted_access_is_not_asked() {
    // All files access already on (granted before, the C# app's grant): no
    // "switch it on" question, straight to the folder.
    const Phone phone;
    FakeUi ui;
    ui.granted = FolderAccess::Granted;
    ui.answers = {Answer::Yes};
    ui.picks = {phone.at("SkyNET")};

    const std::optional<GameFiles> files = run(ui, phone);

    CHECK((files && same(phone.at("SkyNET"), files->user_root)));
    CHECK(ui.asked == Titles{"Pick your SkyNET folder"});
}

void declined_access_copies() {
    // "Copy instead" on the first question.
    const Phone phone;
    FakeUi ui;
    ui.granted = FolderAccess::Askable;
    ui.answers = {Answer::No, Answer::Yes};
    ui.picks = {phone.at("SkyNET")};

    const std::optional<GameFiles> files = run(ui, phone);

    CHECK((files && same(phone.at("external"), files->user_root)));
    CHECK(ui.asked == (Titles{"Play from your SkyNET folder?", "Copy the game"}));
}

void lost_folder_is_told() {
    // The chosen folder is gone: told, forgotten, asked again (the access
    // still on: straight to the folder).
    const Phone phone;
    FakeUi first;
    first.granted = FolderAccess::Granted;
    first.answers = {Answer::Yes, Answer::Yes};
    first.picks = {phone.at("SkyNET")};
    run(first, phone);
    phone.remove("SkyNET");

    FakeUi ui;
    ui.granted = FolderAccess::Granted;
    CHECK(!run(ui, phone));
    CHECK(ui.told == Titles{"SkyNET folder not found"});
    CHECK(ui.asked == (Titles{"Pick your SkyNET folder", "Copy the game"}));
}

void copy_takes_game_folders_only() {
    // A broad pick (the SkyNET folder with other things in it): only the
    // game's data folders are copied.
    const Phone phone;
    phone.write("SkyNET/shock/GAMEDATA/MDMDMAPS.BSA", "fs");
    phone.write("SkyNET/Videos/big.mp4", "video");
    phone.write("SkyNET/notes.txt", "x");
    FakeUi ui;
    ui.answers = {Answer::Yes};
    ui.picks = {phone.at("SkyNET")};

    CHECK(run(ui, phone).has_value());
    CHECK(phone.has("external/gamedata/gamedata/MAP.210"));
    CHECK(phone.has("external/gamedata/shock/GAMEDATA/MDMDMAPS.BSA"));
    CHECK(!phone.has("external/gamedata/Videos"));
    CHECK(!phone.has("external/gamedata/notes.txt"));
}

void picked_gamedata_is_copied() {
    // gamedata itself picked: all of it.
    const Phone phone;
    FakeUi ui;
    ui.answers = {Answer::Yes};
    ui.picks = {phone.at("SkyNET/gamedata")};

    const std::optional<GameFiles> files = run(ui, phone);
    CHECK((files && same(phone.at("external/gamedata"), files->data_dir)));
    CHECK(phone.has("external/gamedata/MAP.210"));
}

void system_mods_only_is_quiet() {
    // A mods folder holding only the baked system mods: nothing to sync,
    // no complaint at every start.
    const Phone phone;
    phone.remove("SkyNET/mods/hd");
    FakeUi first;
    first.answers = {Answer::Yes};
    first.picks = {phone.at("SkyNET")};
    run(first, phone);

    FakeUi ui;
    CHECK(run(ui, phone).has_value());
    CHECK((first.told.empty() && ui.told.empty()));
}

void empty_mods_remove_nothing() {
    // A mods folder picked apart that lists empty (a lost grant reads so):
    // told, and the synced mods stay.
    const Phone phone;
    FakeUi first;
    first.answers = {Answer::Yes};
    first.picks = {phone.at("SkyNET")};
    run(first, phone);
    fs::create_directories(fs::u8path(phone.at("EmptyMods")));

    // Setup menu: Choose your mods folder (row 2), then Play (row 0).
    FakeUi ui;
    ui.choices = {2, 0};
    ui.picks = {phone.at("EmptyMods")};
    CHECK(run(ui, phone, SetupMode::Menu).has_value());

    CHECK(ui.told == (Titles{"Syncing the mods failed", "Syncing the mods failed"}));
    CHECK(phone.has("external/mods/hd/a.png"));
}

void in_place_needs_gamedata() {
    // A folder with Future Shock alone (shock/GAMEDATA) is no SkyNET folder:
    // gamedata is required, shock optional.
    const Phone phone;
    phone.write("FsOnly/shock/GAMEDATA/MDMDMAPS.BSA", "fs");
    FakeUi ui;
    ui.granted = FolderAccess::Granted;
    ui.answers = {Answer::Yes, Answer::No};
    ui.picks = {phone.at("FsOnly")};

    CHECK(!run(ui, phone));
    CHECK(ui.asked == (Titles{"Pick your SkyNET folder", "Not a SkyNET folder",
                              "Copy the game"}));
}

void in_place_gamedata_picked_plays_its_root() {
    // gamedata itself picked: accepted (as C# did), its parent is the root,
    // so settings, saves and mods sit beside gamedata, not in it.
    const Phone phone;
    FakeUi ui;
    ui.granted = FolderAccess::Granted;
    ui.answers = {Answer::Yes};
    ui.picks = {phone.at("SkyNET/gamedata")};

    const std::optional<GameFiles> files = run(ui, phone);

    CHECK(files.has_value());
    if (files) {
        CHECK(same(phone.at("SkyNET/gamedata"), files->data_dir));
        CHECK(same(phone.at("SkyNET"), files->user_root));
    }

    FakeUi again;
    again.granted = FolderAccess::Granted;
    const std::optional<GameFiles> next = run(again, phone);
    CHECK((next && same(phone.at("SkyNET"), next->user_root)));
    CHECK((again.asked.empty() && again.told.empty()));
}

void copy_needs_gamedata() {
    const Phone phone;
    phone.write("FsOnly/shock/GAMEDATA/MDMDMAPS.BSA", "fs");
    FakeUi ui;
    ui.answers = {Answer::Yes, Answer::No};
    ui.picks = {phone.at("FsOnly")};

    CHECK(!run(ui, phone));
    CHECK(ui.asked == (Titles{"Copy the game", "Not a SkyNET folder"}));
}

bool has_words(const std::string& text, const std::vector<std::string>& words) {
    for (const std::string& word : words) {
        if (text.find(word) == std::string::npos) {
            return false;
        }
    }
    return true;
}

void dialogs_ask_for_the_root() {
    // Every dialog names the root: the folder holding gamedata, shock
    // optional (Future Shock).
    const Phone phone;
    phone.write("Other/readme.txt", "x");
    FakeUi ui;
    ui.granted = FolderAccess::Askable;
    ui.answers = {Answer::Yes, Answer::Yes, Answer::No, Answer::No};
    ui.picks = {phone.at("Other")};
    run(ui, phone);

    CHECK(ui.asked == (Titles{"Play from your SkyNET folder?",
                              "Pick your SkyNET folder", "Not a SkyNET folder",
                              "Copy the game"}));
    for (const std::string& text : ui.asked_texts) {
        CHECK(has_words(text, {"gamedata", "shock", "Future Shock"}));
    }
}

}  // namespace

TEST_SUITE("data_setup") {

TEST_CASE("data_setup: fresh start copies") {
    fresh_start_copies();
}

TEST_CASE("data_setup: next start syncs mods") {
    next_start_syncs_mods();
}

TEST_CASE("data_setup: no data asks again") {
    no_data_asks_again();
}

TEST_CASE("data_setup: access plays in place") {
    access_plays_in_place();
}

TEST_CASE("data_setup: granted access is not asked") {
    granted_access_is_not_asked();
}

TEST_CASE("data_setup: declined access copies") {
    declined_access_copies();
}

TEST_CASE("data_setup: lost folder is told") {
    lost_folder_is_told();
}

TEST_CASE("data_setup: empty mods remove nothing") {
    empty_mods_remove_nothing();
}

TEST_CASE("data_setup: copy takes game folders only") {
    copy_takes_game_folders_only();
}

TEST_CASE("data_setup: picked gamedata is copied") {
    picked_gamedata_is_copied();
}

TEST_CASE("data_setup: system mods only is quiet") {
    system_mods_only_is_quiet();
}

TEST_CASE("data_setup: in place needs gamedata") {
    in_place_needs_gamedata();
}

TEST_CASE("data_setup: in place gamedata picked plays its root") {
    in_place_gamedata_picked_plays_its_root();
}

TEST_CASE("data_setup: copy needs gamedata") {
    copy_needs_gamedata();
}

TEST_CASE("data_setup: dialogs ask for the root") {
    dialogs_ask_for_the_root();
}

}  // TEST_SUITE

}  // namespace skynet_tests
