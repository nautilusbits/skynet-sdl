#pragma once

// File > New Map... and New Mission... (Port of
// SkyNet.Edit/EditorApp.NewMap.cs): the wizards over NewMaps and NewMissions,
// writing into the save mod, which is then mounted on top. A new map joins the
// open mission as an instance (its layer edited as any map's); a new mission
// opens. The commands map.new and mission.new do the same without the windows.

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "assets/missions/mod_missions.h"
#include "assets/mods/mod_maps.h"
#include "editor/new_map.h"
#include "editor/new_mission.h"
#include "formats/map_writer.h"

namespace retroeng {
class VirtualFileSystem;
}
namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class EditorSession;
class MissionBrowser;
class MissionOpener;
class ModMounts;
class SaveAsWindow;
class SaveSlot;
class UnsavedPrompt;

class NewMapWindows {
public:
    NewMapWindows(EditorSession& session, SaveSlot& save_slot,
                  SaveAsWindow& save_as, ModMounts& mods, MissionOpener& opener,
                  UnsavedPrompt& prompt, MissionBrowser& missions);

    void ask_map();
    void ask_mission();
    void draw_map();
    void draw_mission();
    void register_commands(retroeng::commands::CommandRegistry& commands);
    /// When a level made is shown: now (outside the panels), or at the next
    /// frame (from a panel).
    enum class ShowAt { now, next_frame };

    /// Makes spec in the save mod and adds it to the open mission; the error,
    /// null when made.
    std::optional<std::string> create_map(NewMapSpec spec,
                                          ShowAt show = ShowAt::next_frame);
    /// Makes a mission of new maps (settings in play order) in the save mod and
    /// opens it; the error, null when made.
    std::optional<std::string> create_mission(
        int number, const std::vector<formats::MapSetting>& settings,
        const std::string& objective);
    std::set<int> taken_maps();
    std::set<int> taken_missions();

    /// The settings a new map starts from.
    const NewMapSpec& map_settings() const { return new_map_; }
    const std::string& objective() const { return new_objective_; }

private:
    enum class MapFormRows { OneMap, EveryMap };

    /// The map choices shared by both windows.
    void map_form(NewMapSpec& spec, MapFormRows rows);
    /// Where Create writes, or why it cannot; the last error.
    void new_target();
    /// The save mod's folder; none: Save As asks for one.
    std::optional<std::string> save_folder_or_ask();
    /// The save mod mounted on top and the block store's mods again: the new
    /// files resolve from now on.
    void mounted();
    /// Every user mod in the folder, on or off: a number one of them has is
    /// taken.
    std::unique_ptr<retroeng::VirtualFileSystem> all_mods();

    EditorSession& session_;
    SaveSlot& save_slot_;
    SaveAsWindow& save_as_;
    ModMounts& mods_;
    MissionOpener& opener_;
    UnsavedPrompt& prompt_;
    MissionBrowser& missions_;
    bool show_new_map_ = false;
    bool show_new_mission_ = false;
    NewMapSpec new_map_{mods::ModMaps::first_new, formats::MapSetting::Outdoor};
    int new_mission_ = missions::ModMissions::first_new;
    std::string new_objective_{NewMissions::default_objective};
    char new_objective_buf_[201] = {};
    std::vector<formats::MapSetting> new_mission_maps_{
        formats::MapSetting::Outdoor};
    std::optional<std::string> new_error_;
};

}  // namespace skynet::editor
