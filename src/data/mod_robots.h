#pragma once

// Port of SkyNet.Data/ModRobots.cs: robot types a mod adds or changes, one flat
// file per robot: robots/<name>.json (docs/modding.md, "Robots"). Each file is
// one row over a base row of the enemy type table: the keys it gives replace the
// base's, a key left out or null keeps it. Flat on purpose (one record, plain
// numbers and names), so a grid editor maps it 1:1. Lists (segments, death
// parts, the AIS script and its frame sounds) are taken whole from another type
// by id.
//
//   enemy_types.json  rows 0..170 (DOS)
//   robots/a.json     "type": 0    -> row 0 changed
//   robots/b.json     "type": 200  -> row 200 added (171..199 empty placeholders)

#include <string>
#include <vector>

#include "retroeng/core/virtual_file_system.h"
#include "formats/ais_data.h"

namespace skynet::data {

class ModRobots {
public:
    /// Where the robot files are in a mod.
    static constexpr const char* folder = "robots/";

    /// The highest type id a mod robot may take (a spawn sprite's type is
    /// 16-bit; a map layer marker's enemy reaches it too).
    static constexpr int max_type = 1023;

    /// The keys a robot file may have.
    static const std::vector<std::string>& keys();

    /// `table` with the robot files of `mods` applied (in file-name order); the
    /// same rows when there are none. A bad file throws std::runtime_error
    /// naming the mod, the file and the place in it.
    static std::vector<formats::EnemyType> apply(
        const std::vector<formats::EnemyType>& table,
        retroeng::VirtualFileSystem* mods);
};

}  // namespace skynet::data
