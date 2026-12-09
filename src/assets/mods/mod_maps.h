#pragma once

// Port of SkyNet.Game/Mods/ModMaps.cs: the maps the mods add. A mod carries
// maps/MAP.NNN in the DOS format under a number the map archive lacks (the
// highest mod that has it wins); GameData::load_map reads it through the map
// resolver installed here, and the bake's MAP.NNN input does the same. A DOS map
// is never replaced: a mission instance's layer edits it. Its ground is a mod's
// maps/WLD.NNN (MapTerrains) and its briefing briefings/NNN.TXT (ModMissions).
//
// New numbers 720..799 are free in both data sets (SkyNET's maps run 200-696,
// Future Shock's 001-719 and 803, 900, 957).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::mods {

class ModMaps {
public:
    /// The range the editor gives new maps: no SkyNET or Future Shock map has
    /// these numbers.
    static constexpr int first_new = 720;
    static constexpr int last_new = 799;

    /// The map's path in a mod: maps/MAP.NNN.
    static std::string path_of(int map);

    /// The map numbers the mods in `vfs` carry, ascending. `vfs` null: none.
    static std::vector<int> numbers(const retroeng::VirtualFileSystem* vfs);

    /// MAP.<map> in `vfs`; none when no mod has one that parses (logged).
    static std::optional<std::vector<std::uint8_t>> find(
        const retroeng::VirtualFileSystem* vfs, int map);

    /// The number of a file name "MAP.NNN"; -1 for anything else
    /// ("MAP.210.layer.json" too).
    static int map_of(std::string_view name);

    /// Installs the resolver for `vfs` (none when no mod adds a map).
    static void install(const retroeng::VirtualFileSystem* vfs);
};

}  // namespace skynet::mods
