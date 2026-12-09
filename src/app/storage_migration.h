#pragma once

// Port of SkyNet.Game/Storage/StorageMigration.cs. Android: moving the
// player's files between storage places. Settings, console history, saves and
// demos follow the player to a new user folder (a switch between in place and
// the copy); an older build's mods folder moves to the new one.

#include <string>

namespace skynet::app {

class StorageMigration {
public:
    /// Copies the user files of `from` into `to` where the target is missing
    /// or older; the old files stay. Returns how many were copied.
    static int copy_user_files(const std::string& from, const std::string& to);

    /// Moves the files of `from` into `to` (e.g. baked maps across volumes),
    /// keeping files already there with the same size. Each source file goes
    /// once its copy is complete; a move cut short is finished by the next.
    /// Throws std::filesystem::filesystem_error when a file cannot be copied.
    /// Returns how many files were copied.
    static int move_tree(const std::string& from, const std::string& to);

    /// True when both paths name one folder, however spelled: "a/b/",
    /// "a/x/../b", a link on the way (Android's /sdcard ─► /storage/emulated/0).
    static bool same_folder(const std::string& a, const std::string& b);
};

}  // namespace skynet::app
