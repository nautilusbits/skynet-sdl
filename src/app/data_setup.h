#pragma once

// Port of SkyNet.Android/DataSetup.cs: the game's files at each Android
// start, before the game. With All files access the user picks the SkyNET
// folder copied to the phone (as on the PC: gamedata/, shock/GAMEDATA,
// mods/) and the game reads and writes it in place, copying nothing. Without
// (declined, a store build) the picked folder is copied into the app's
// external folder, which then plays the install folder's part; its mods/ (or
// a mods folder picked apart) is synced in at every start (ModSync).
//
//   older build's mods ─► moved once
//   chosen folder readable? ─yes─► in place
//      └gone─► "can't read it" ─► forget ─┐
//   copied before? ─yes─► sync mods ─► copy ◄┘
//      └no─► "play in place?" ─allow─► All files access ─► picker ─► path, data, writable? ─► remember
//              └copy instead, refused, store build ─► picker ─► data in it? ─► copy (progress)
//
// The dialogs, the access and the picker are SetupUi's (Android:
// android_setup.cpp); the flow runs on the game's thread and waits for them.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/platform/picked_tree.h"
#include "storage/storage_choice.h"

namespace skynet::app {

/// An answer of SetupUi::ask.
enum class Answer { Yes, No };

/// A dialog's title and message.
struct Prompt {
    std::string title;
    std::string text;
};

/// The setup's dialogs, the storage access and the folder picker; each call
/// waits for the user.
class SetupUi {
public:
    virtual ~SetupUi() = default;

    /// A message with two buttons; the one tapped.
    virtual Answer ask(const Prompt& prompt, const std::string& yes,
                       const std::string& no) = 0;
    /// A message with an OK button; returns once tapped.
    virtual void tell(const Prompt& prompt) = 0;
    /// A list and a button to leave: the index tapped, or -1 for the button.
    virtual int choose(const std::string& title,
                       const std::vector<std::string>& items,
                       const std::string& leave) = 0;
    /// Shows or updates a progress without buttons ("MAP.210", 3 of 9; a
    /// total of 0 is unknown).
    virtual void progress(const std::string& title, const std::string& what,
                          int done, int total) = 0;
    virtual void progress_done() = 0;

    virtual storage::FolderAccess access() = 0;
    /// Asks for the access; whether it is granted once the user is back.
    virtual bool request_access() = 0;
    /// The system's folder picker; null when the user backs out.
    virtual std::unique_ptr<retroeng::platform::PickedTree> pick() = 0;
};

/// What the game plays with: the data folder and the user folder (settings,
/// saves, mods/, logs/), laid out as the desktop's install folder.
struct GameFiles {
    std::string data_dir;
    std::string user_root;
};

/// A normal start, or the launcher's Setup shortcut (its menu).
enum class SetupMode { Start, Menu };

/// The app's folders.
struct SetupPlaces {
    /// The internal files folder: the choices.
    std::string app_folder;
    /// The external files folder: the copy's install folder.
    std::string external;
    /// The primary storage's root (/storage/emulated/0).
    std::string primary_root;
};

class DataSetup {
public:
    DataSetup(SetupUi& ui, SetupPlaces places);

    /// The game's files, asked for when needed; nothing when the user quits.
    std::optional<GameFiles> get(SetupMode mode);

    /// The mods' folder in a user folder.
    static std::string mods_of(const std::string& user_root);
    /// The logs' folder in a user folder.
    static std::string logs_of(const std::string& user_root);

private:
    /// The Setup menu's rows.
    enum class Row { Play, ChangeFolder, ToCopy, ToInPlace, CopyAgain, PickMods, SyncNow };
    /// When a sync tells the user how it went.
    enum class Report { Problems, Always };

    storage::StoragePlan plan();
    std::optional<GameFiles> start(const storage::StoragePlan& plan);
    std::optional<GameFiles> menu();
    std::vector<Row> rows(storage::StorageKind kind);
    void move_to(const std::string& current);
    void to_copy();
    std::optional<std::string> choose_in_place(const Prompt& intro,
                                               const std::string& no);
    std::optional<std::string> path_of(const retroeng::platform::PickedTree& tree) const;
    std::optional<std::string> pick_and_copy(const Prompt& intro,
                                             const std::string& no);
    std::optional<Prompt> copy_all(retroeng::platform::PickedTree& tree,
                                   const std::vector<retroeng::MirrorFile>& files);
    void sync_mods(Report report);
    void pick_mods();
    void move_old_files();

    void keep(const retroeng::platform::PickedTree& tree, const char* key) const;
    std::string kept(const char* key) const;
    std::unique_ptr<retroeng::platform::PickedTree> reopen(const char* key) const;

    std::string copy_root() const;
    std::string mods_dir() const;

    SetupUi& ui_;
    SetupPlaces places_;
    storage::StorageChoice choice_;
};

}  // namespace skynet::app
