#pragma once

// Port of SkyNet.Edit/NewMission.cs: File > New Mission makes a mission the
// game lists and can finish (ModMissions): each map made by NewMaps, every map
// but the last ending in a doorway to the next (arrival set 0), the last in the
// objective pad; the mission file missions/MNN.json (one instance per map, the
// doorways as links, play on foot from the first map's start) and the briefing
// briefings/NNN.TXT whose [M1] entry is the one objective the pad counts.
//
//   MAP.720 start → doorway ─link→ MAP.721 (set 0) → … → MAP.72N pad:
//   objective 1 of 1 → MISSION COMPLETE

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "editor/new_map.h"
#include "formats/game_data.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::editor {

/// File > New Mission's choices: its number, its maps in play order and the
/// objective its briefing states.
struct NewMissionSpec {
    int number = 0;
    std::vector<NewMapSpec> maps;
    std::string objective = "Reach the exit.";
};

class NewMissions {
public:
    static constexpr const char* default_objective = "Reach the exit.";

    /// The mission numbers in use: the data set's table and every mod's mission
    /// file.
    static std::set<int> taken(formats::GameKind game,
                               const retroeng::VirtualFileSystem* mods);

    /// The first mission number of the mod range not in `taken`; -1 when full.
    static int first_free(const std::set<int>& taken);

    /// Why `spec` cannot be made; nullopt when it can.
    static std::optional<std::string> refuse(
        const NewMissionSpec& spec, const formats::GameData& data,
        const std::set<int>& taken_missions,
        const std::set<int>& taken_maps);

    /// Writes the mission's maps, file and briefing into the folder mod
    /// `mod_folder`; the paths written. Throws std::runtime_error when a map
    /// cannot be made or written.
    static std::vector<std::string> write(
        const formats::GameData& data, const std::string& mod_folder,
        const NewMissionSpec& spec);

    /// The briefing a mission starting on MAP.`map` names: "NNN.TXT", as DOS's.
    static std::string briefing_name(int map);
};

}  // namespace skynet::editor
