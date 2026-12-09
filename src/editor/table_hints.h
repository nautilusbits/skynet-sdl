#pragma once

// Port of SkyNet.Edit/TableHints.cs (editor-tools plan, T6): the tables the
// Tables window edits and how their columns are edited: sounds, models, ammo
// types, pools and weapons as combos of names, the difficulty's multipliers as
// decimals.
//
//   weapons  ammo_types  ammo_pools  impact_pieces  items  difficulty
//   robots   sprite_models  effects
//
// RobotTableSource.cs and SpriteModelTable.cs are other slices: their sources
// are passed in (null: the table is left out). The `sounds` table
// (SoundSettingsSource) is appended by EditorTables::make().

#include <memory>
#include <string>
#include <vector>

#include "editor/table_grid.h"
#include "editor/table_sources.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class TableHints {
public:
    /// The .3D files of the model archives ("LASER1.3D"), for the tables'
    /// model combos (MDMDOBJS.BSA then MDMDENMS.BSA, ordinal by name, once
    /// each ignoring case).
    static std::vector<std::string> model_files(const formats::GameData& data);

    /// The sound ids' archive names (SoundIds::names()).
    static std::vector<std::string> sound_names();

    /// "-1 none" then each sound id with its clip.
    static std::vector<GridChoice> sound_choices(
        const std::vector<std::string>& sounds);

    /// The tables, in the window's order; `models` the .3D names, `sounds` the
    /// sound ids' clips. `robots` (RobotTableSource) goes after difficulty and
    /// `sprite_models` (SpriteModelSource) before effects; null leaves the
    /// table out.
    static std::vector<std::unique_ptr<TableSource>> sources(
        const std::vector<std::string>& models,
        const std::vector<std::string>& sounds,
        std::unique_ptr<TableSource> robots = nullptr,
        std::unique_ptr<TableSource> sprite_models = nullptr);
};

}  // namespace skynet::editor
