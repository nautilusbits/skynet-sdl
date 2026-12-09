#pragma once

// Port of SkyNet.Game/Mods/ModMissions.cs: the missions the mods add,
// missions/MNN.json (docs/formats/mission.md) under a number the game's mission
// table lacks, of the data set's game. Each becomes a row after the table's
// (MissionTable::playable): its start instance's map and its vehicle. The game
// lists them (the console's `mission`, --mission N, saves) but no campaign
// reaches them. A file that does not read is logged and left out. The briefing
// a mission file names is the mods' briefings/NNN.TXT when MDMDBRIF.BSA lacks
// it. Read when the mods mount (ModContent::mount).
//
//   mods/<name>/missions/M20.json      the world: instances, links, start
//                   maps/MAP.720, WLD.720  the maps it adds
//                   briefings/720.TXT     [M1]..[M5]: the objectives

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "formats/game_data.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"

namespace retroeng {
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::missions {

class ModMissions {
public:
    /// The numbers the editor gives new missions (SkyNET's table runs 1-8,
    /// Future Shock's 1-19).
    static constexpr int first_new = 20;
    static constexpr int last_new = 99;

    /// The briefing's path in a mod: briefings/NNN.TXT.
    static std::string briefing_path(std::string_view name);

    /// The mods' added missions of `game`, by number.
    static std::vector<missions::Mission> for_game(formats::GameKind game);

    /// Added mission `number`'s file; null when no mod adds it.
    static std::shared_ptr<missions::MissionFile> file(formats::GameKind game,
                                                       int number);

    /// A briefing the mods carry (briefings/NNN.TXT); nullopt when none has
    /// it.
    static std::optional<std::vector<std::uint8_t>> briefing(
        const std::string& name);

    /// The added missions of `vfs` (its files that read); null: none.
    static void install(
        const std::shared_ptr<retroeng::VirtualFileSystem>& vfs);
};

}  // namespace skynet::missions
