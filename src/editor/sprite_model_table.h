#pragma once

// Port of SkyNet.Edit/SpriteModelTable.cs (SpriteModelSource): the moddable
// table `sprite_models` in the Tables window (editor-tools plan, T3): a sprite
// drawn as a mod's glTF model in the enhanced look (SpriteModels). No shipped
// rows: the base is the mods under the save mod over an empty table; rows come
// from the sprite viewer's "Replace with 3D model...".
//
//   sprite (read-only) | model | scale | yaw | spin | bob | offsetY
//   214/007            | medkit.glb | 0 | 0 | 90 | 4 | 0   (scale 0: the
//                                                          sprite's height)
//
// The save writes only the rows that differ from the base, one row a line, as
// the other table files do; a sprite that is not BANK/RECORD is refused before
// anything is written.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "editor/table_sources.h"

namespace skynet::data {
struct SpriteModelRow;
}

namespace skynet::editor {

class SpriteModelSource final : public TableSource {
public:
    static constexpr const char* sprite = "sprite";
    static constexpr const char* model = "model";

    SpriteModelSource();

    /// The table's name ("sprite_models").
    const std::string& name() const override { return name_; }

    std::string path_of(const std::string& folder) const override;
    const std::vector<GridColumn>& columns() const override {
        return columns_;
    }
    bool can_add() const override { return false; }
    bool writable() const override { return true; }

    LoadedTable load(retroeng::VirtualFileSystem* under,
                     const std::optional<std::string>& folder) const override;

    std::vector<std::string> save(const std::string& folder,
                                  const std::vector<Row>& base_rows,
                                  const std::vector<Row>& rows) const override;

    /// The table takes no new rows (C# NewRow(from, rows) returns null).
    std::optional<Row> new_row(const Row& from,
                               const std::vector<Row>& rows) const override;

    /// The column of `key`; -1 when there is none (C# ColumnOf).
    static int column_of(std::string_view key);

    /// A new row: `sprite_key` as `model_name` at the sprite's height, unturned,
    /// still.
    static Row new_row(const std::string& sprite_key,
                       const std::string& model_name);

private:
    static Row cells(const data::SpriteModelRow& row);
    static std::vector<Row> cells_of(
        const std::vector<data::SpriteModelRow>& rows);

    std::string name_;
    std::vector<GridColumn> columns_;
};

}  // namespace skynet::editor
