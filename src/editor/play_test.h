#pragma once

// Port of SkyNet.Edit/PlayTest.cs: Play > Play-test in game window. The edited
// document is written to a scratch mod (ModName, in the editor's mods folder,
// never the mod a Save goes to, gone when the editor closes) and the game exe
// is started on the edited map over the user's mods and that one.

#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::editor {

class EditDocument;

class PlayTest {
public:
    /// The scratch mod's folder name.
    static constexpr const char* mod_name = "_playtest";

    /// The game's exe beside the editor's.
    static const char* game_exe();

    /// The scratch mod's folder in `mods_dir`.
    static std::string folder(const std::string& mods_dir);

    /// Writes `doc` to the scratch mod; the paths written, relative to it.
    static std::vector<std::string> write(EditDocument& doc,
                                          const std::string& mods_dir);

    /// Removes the scratch mod (that one folder only).
    static void remove(const std::string& mods_dir);

    /// The game's command line: the data and mods folders, `user_mods` in
    /// their order with the scratch mod on top, MAP.`map` without its
    /// briefing, the editor's link port; with `eye` the soldier's eye there
    /// (noclip) looking along `yaw_degrees`.
    static std::vector<std::string> arguments(
        const std::optional<std::string>& data_dir, const std::string& mods_dir,
        const std::vector<std::string>& user_mods, int map, int link_port,
        const std::optional<retroeng::Vec3>& eye = std::nullopt,
        const std::optional<float>& yaw_degrees = std::nullopt);
};

}  // namespace skynet::editor
