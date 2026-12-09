#pragma once

// Port of SkyNet.Game/Mods/MapTerrains.cs: the mods' terrains, maps/WLD.NNN, a
// whole WLD in the DOS format standing in for the data folder's (the highest mod
// that has it wins), behind GameData::load_wld (GameData::set_wld_resolver,
// installed when the mods mount) and the bake's WLD.NNN input, so the drawn
// ground, collision, spawns and the editor read it. A file that does not read as
// a WLD is logged under [Mods] and the DOS one stays.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::mods {

class MapTerrains {
public:
    /// The terrain's path in a mod: maps/WLD.NNN.
    static std::string path_of(int map);

    /// The DOS file name, WLD.NNN.
    static std::string file_name(int map);

    /// MAP.<map>'s terrain in `vfs`; none when no mod has a valid one.
    static std::optional<std::vector<std::uint8_t>> find(
        const retroeng::VirtualFileSystem* vfs, int map);

    /// The map number of an input name "WLD.NNN"; -1 for anything else.
    static int map_of(std::string_view name);

    /// Installs the resolver for `vfs` (none when no mod has a terrain).
    static void install(const retroeng::VirtualFileSystem* vfs);
};

}  // namespace skynet::mods
