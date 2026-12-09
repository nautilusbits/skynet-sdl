#pragma once

// Port of SkyNet.Formats/NetLevelList.cs: NETLEVEL.PRS, the DOS network level
// list (a loose file next to the BSAs): one [levelN] section per deathmatch
// arena, key = value lines, ';' comments (also after a value).

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One deathmatch arena of NETLEVEL.PRS: its description, map, player cap
/// (0 = unlimited), time of day, goal (time, points, kills or lives), the DOS
/// scoring (points per kill and per hit, points lost per death), the item
/// counts the host scatters over the map's item markers, and whether taken
/// items come back (replenish).
struct NetLevel {
    std::string name;
    int map = 0;
    int max_players = 0;
    std::string time_setting;
    std::string goal;
    int scoring_kill = 0;
    int scoring_death = 0;
    int scoring_hit = 0;
    std::map<std::string, int> items;
    bool replenish = false;

    /// The map's file name, MAP.NNN.
    std::string map_name() const;
    int count(std::string_view item) const;
};

class NetLevelList {
public:
    static constexpr const char* file_name = "NETLEVEL.PRS";

    /// The item keys, in the order the host places them.
    static const std::array<const char*, 12>& item_keys();
    /// The weapon categories (placed on the weapon spots, marker 101/102).
    static const std::array<const char*, 4>& weapon_keys();
    /// The Godot port's list when the file is missing.
    static const std::array<int, 10>& built_in_maps();

    static std::vector<NetLevel> parse(ByteSpan bytes);
    static std::vector<NetLevel> built_in();
    /// The Godot port's defaults for a map NETLEVEL.PRS does not list.
    static NetLevel default_level(int map);
    /// The entry for `map`, or the defaults.
    static NetLevel for_map(const std::vector<NetLevel>& levels, int map);

    /// "MAP.605", "605" or "map.605" -> 605; nullopt otherwise.
    static std::optional<int> parse_map_name(std::string_view text);
};

}  // namespace skynet::formats
