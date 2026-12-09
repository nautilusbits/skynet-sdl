#pragma once

// Port of SkyNet.Edit/RobotTableSource.cs: the robot types in the Tables grid,
// one row a type, the columns the keys of a robot file (ModRobots,
// docs/modding.md#robots). The base is the enemy type table with the robot
// files of the mods under the save mod; a changed row goes to the save mod as
// one robots/<name>.json holding the keys that differ from its base type's
// table row; a new row is a new type over a table type ("base").
//
//   enemy_types (in effect) --> table row of base --+
//   robots/*.json under the save mod ---------------+--> Base
//   save mod's robots/*.json --> Rows
//   robots/type-200.json { "type": 200, "base": 0, "hitPoints": 300 }
//
// resolver() gives the rows as the game reads them once saved, in memory:
// UnsavedRobots puts it into GameTables::set_robot_resolver.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "data/game_tables.h"
#include "editor/table_sources.h"
#include "formats/ais_data.h"

namespace skynet::editor {

class RobotTableSource final : public TableSource {
public:
    /// The grid's name for the robot types.
    static constexpr const char* table_name = "robots";

    /// An AI state's name ("walker"), else its number.
    static std::string state_name(int state);

    RobotTableSource(std::vector<std::string> models,
                     std::vector<std::string> sounds);

    const std::string& name() const override { return name_; }
    std::string path_of(const std::string& folder) const override;
    const std::vector<GridColumn>& columns() const override {
        return columns_;
    }
    bool can_add() const override { return true; }
    bool writable() const override { return true; }

    LoadedTable load(retroeng::VirtualFileSystem* under,
                     const std::optional<std::string>& folder) const override;

    std::vector<std::string> save(
        const std::string& folder, const std::vector<Row>& base_rows,
        const std::vector<Row>& rows) const override;

    std::optional<Row> new_row(const Row& from,
                               const std::vector<Row>& rows) const override;

    /// The robot types `rows` (read now) make over an enemy type table, as
    /// the game reads them once saved: a robot file per row that differs from
    /// its table type. std::runtime_error when a row would not read.
    data::GameTables::RobotResolver resolver(
        const std::vector<Row>& rows) const;

private:
    static std::vector<GridColumn> make_columns(
        const std::vector<std::string>& models,
        const std::vector<std::string>& sounds);

    /// The column of robot key `key`; -1 when none.
    static int col(std::string_view key);

    /// A robot file's row over rows (its base's table row, the file's keys on
    /// top); its file name kept by type.
    void over(std::map<int, Row>& rows, std::string_view bytes,
              const std::string& label, const std::string& file_name,
              std::map<int, std::string>& files) const;

    /// A table type as a robot file's keys: lists (script, segments, death)
    /// by its own id.
    Row flat(const formats::EnemyType& type) const;

    /// One robot file: type, base when it is not the type itself, then the
    /// keys that differ from the base's table row.
    std::string write(const Row& row) const;

    /// Throws std::runtime_error when a file to write would not read.
    void check(const std::vector<
               std::pair<std::string, std::optional<std::string>>>& writes)
        const;

    std::string name_;
    std::vector<GridColumn> columns_;
    /// The table in effect under the save mod; the files each type's row comes
    /// from (the save mod's, the mods' under it).
    mutable std::vector<formats::EnemyType> table_;
    mutable std::map<int, std::string> own_;
    mutable std::map<int, std::string> under_files_;
};

}  // namespace skynet::editor
