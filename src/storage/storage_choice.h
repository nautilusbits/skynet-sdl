#pragma once

// Port of SkyNet.Game/Storage/StorageChoice.cs. Android: the SkyNET folder the
// user chose to play from in place, remembered in a file of the app's folder
// and checked each start. The folder is laid out as on the desktop: data in
// gamedata/ (Future Shock in shock/GAMEDATA), mods/, logs/, settings and saves
// beside them.
//
//   chosen? ─yes─► access, data, writable? ─yes─► InPlace
//      │                   └no─► Lost (forget, plan again)
//      └no─► copied before? ─yes─► Copied
//               └no─► store build? ─yes─► CopyFlow
//                        └no─► AskAccess

#include <optional>
#include <string>

namespace skynet::storage {

/// Whether the game may read and write shared storage by path (Android's All
/// files access; the storage permission before Android 11).
enum class FolderAccess {
    Granted,
    /// Not granted, but the user can be asked.
    Askable,
    /// A store build: never asked, the files are copied.
    Unavailable,
};

/// What a start does with the game's files (StorageChoice::plan).
enum class StorageKind {
    /// The chosen folder, read and written in place.
    InPlace,
    /// The copy in the app's folder.
    Copied,
    /// The chosen folder is gone or unreadable: say so, forget it, plan again.
    Lost,
    /// Nothing yet: ask for access to play in place (declined: copy).
    AskAccess,
    /// Nothing yet and no access to ask for: copy.
    CopyFlow,
};

/// A start's plan; `data_dir` is the data folder for InPlace and Copied.
struct StoragePlan {
    StorageKind kind = StorageKind::AskAccess;
    std::optional<std::string> data_dir;
};

class StorageChoice {
public:
    /// In a copy's folder while the copy runs: a copy cut short is no copy.
    static constexpr const char* copy_running = ".copy-running";

    /// `app_folder`: the app's own folder, which keeps the choice's file.
    explicit StorageChoice(std::string app_folder);

    /// The chosen folder, or nothing.
    std::optional<std::string> folder() const;

    void choose(const std::string& folder) const;
    void forget() const;

    /// What this start does, given the access and the copy's folder.
    StoragePlan plan(FolderAccess access, const std::string& copy_root) const;

    /// The data folder in a copy: sky_net_data, else at any depth (a
    /// picked parent folder, e.g. gamedata/gamedata). Nothing when none or
    /// while copy_running is there.
    static std::optional<std::string> find_copy(const std::string& copy_root);

    /// SkyNET's data in a root: its gamedata/ (any case), or the root itself
    /// when it is the data folder (a C# choice, a copy of gamedata picked
    /// alone). Future Shock alone (shock/) is no data: it plays from SkyNET's.
    static std::optional<std::string> sky_net_data(const std::string& root);

    /// Writes and deletes a probe file: settings, saves, mods and logs go there.
    static bool is_writable(const std::string& folder);

private:
    std::string choice_file() const;

    std::string app_folder_;
};

}  // namespace skynet::storage
