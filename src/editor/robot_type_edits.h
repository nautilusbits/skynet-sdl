#pragma once

// Port of SkyNet.Edit/RobotTypeEdits.cs: a robot's type in the Details panel,
// read and set on the Tables grid's robots rows (Tables > Save or File > Save
// writes the type's robots/*.json), and "Make unique": a new mod robot type
// copied from the instance's, given to that instance only.
//
//   marker @key -- enemy --> robots row (type) <-- every marker of that type
//   Make unique: robots row N+1 = copy of row type; marker @key enemy = N+1
//   (one undo step)

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "editor/entity_details.h"
#include "editor/table_grid.h"

namespace retroeng::editor {
class UndoStack;
}  // namespace retroeng::editor

namespace skynet::editor {

class EditDocument;
class TableGrid;

class RobotTypeEdits {
public:
    /// The grid keys the Details panel shows, in order.
    static const std::vector<std::string>& shown();

    /// The grid's key of type `type`.
    static std::string key(int type);

    /// The column of grid key `column_key`; -1 when none.
    static int column(const TableGrid& grid, std::string_view column_key);

    /// The types a robot may take: every row with a model ("12 flencer").
    static std::vector<DetailChoice> choices(const TableGrid& grid);

    /// Type `type`'s name: its model's ("flencer"); "" when the grid has no
    /// such row.
    static std::string name(const TableGrid& grid, int type);

    /// Type `type`'s model file ("FLENCER.3D"); null when none.
    static std::optional<std::string> model_file(const TableGrid& grid,
                                                 int type);

    /// Sets key `column_key` of type `type`'s row, one undo step (a run of
    /// edits to one cell merges).
    static std::string set(TableGrid& grid,
                           retroeng::editor::UndoStack& history, int type,
                           const std::string& column_key, CellValue value);

    /// "Make unique": a new type copied from the robot `entity`'s own, given to
    /// that robot only, one undo step on the document's history (the grid's row
    /// and the layer's set together). Returns the new type.
    /// mods::MapLayerException when the entity is no robot or no type is
    /// free.
    static int make_unique(EditDocument& doc, TableGrid& grid,
                           const std::string& layer, int entity);
};

}  // namespace skynet::editor
