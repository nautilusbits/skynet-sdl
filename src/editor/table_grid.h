#pragma once

// Port of SkyNet.Edit/TableGrid.cs: how the editor's Tables window edits one
// game table's rows (editor-tools plan, T6). A cell is null, a whole number, a
// decimal or text; a column says which and, for a combo, its choices; each edit
// is one undo step; the cells that differ from the base are what a save writes.
//
// The C# RetroEng.Content.ITableSource lives in table_sources.h (the C++ engine
// has no counterpart); TableGrid keeps a reference to it, as the C# class did,
// and holds no file handling of its own.

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/editor/undo_stack.h"

namespace retroeng {
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::editor {

class TableSource;

/// How a grid cell is edited: a whole number, a decimal, free text, or one of
/// a list.
enum class CellKind { Int, Float, Text, Choice };

/// One cell: null, a whole number (the C# long), a decimal (double) or text.
using CellValue = std::variant<std::monostate, long long, double, std::string>;

/// One row's cells; column 0 is the row's key.
using Row = std::vector<CellValue>;

/// One value a Choice cell may take, as the combo shows it.
struct GridChoice {
    CellValue value;
    std::string label;
};

/// A grid column: the file's key, how its cells are edited, the choices of a
/// combo and whether the cell is read-only.
struct GridColumn {
    GridColumn(std::string column_key, CellKind column_kind,
               std::vector<GridChoice> column_choices = {},
               bool is_read_only = false);

    std::string key;
    CellKind kind = CellKind::Int;
    std::vector<GridChoice> choices;
    bool read_only = false;

    /// The choice's label for `value`; the plain value when it is none of them.
    std::string label(const CellValue& value) const;
};

/// What a source loads: the rows under the save mod (the base) and the rows
/// with the save mod's file over them.
struct LoadedTable {
    std::vector<Row> base;
    std::vector<Row> rows;
};

/// A table in the grid: the source's base and current rows by key, each edit a
/// step of an UndoStack (Edit > Undo), the cells that differ from the base, and
/// Save into the mod.
///
///   layers under the save mod -> Base  (diff: amber cells)
///   save mod's file over them -> Rows  -> Save -> only the changed rows
class TableGrid {
public:
    /// Reads `source` with the mods `under` the save mod and the save mod's
    /// folder `folder` (nullopt: none chosen).
    TableGrid(const TableSource& source, retroeng::VirtualFileSystem* under,
              std::optional<std::string> folder);

    /// Raised after the rows changed (an edit, its undo or redo) or were saved.
    std::function<void()> changed;

    const TableSource& source() const { return *source_; }

    /// The save mod's folder the rows were read from and go to.
    const std::optional<std::string>& folder() const { return folder_; }

    const std::vector<GridColumn>& columns() const;

    const std::vector<Row>& rows() const { return rows_; }

    /// Whether the rows differ from the mod's files (an edit not saved).
    bool dirty() const;

    /// Rows that differ from the base (the ones a save writes).
    int changed_rows() const;

    /// The row's key, as text.
    static std::string key_of(const Row& row);

    /// The row of `key`; null when none.
    const Row* row(const std::string& key) const;

    /// The base row of `row`'s key; null for a row the base does not have.
    const Row* base_of(const Row& row) const;

    bool cell_changed(const Row& row, int column) const;
    bool row_changed(const Row& row) const;

    /// Sets a cell as one undo step (a run of edits to one cell merges into
    /// one).
    std::string set(retroeng::editor::UndoStack& history,
                    const std::string& key, int column, CellValue value);

    /// Puts a cell back to its base value.
    std::string revert_cell(retroeng::editor::UndoStack& history,
                            const std::string& key, int column);

    /// Puts a row back to its base; a row the base does not have goes.
    std::string revert_row(retroeng::editor::UndoStack& history,
                           const std::string& key);

    /// Adds a row copied from `from_key`'s under a free key; returns its key,
    /// or nullopt.
    std::optional<std::string> add_row(retroeng::editor::UndoStack& history,
                                       const std::string& from_key);

    /// Adds `replacement`, or replaces the row of its key, as one undo step.
    std::string put(retroeng::editor::UndoStack& history, Row replacement);

    /// Writes the changed rows into folder(); returns the files written or
    /// removed.
    std::vector<std::string> save();

    // ---- cells ----

    /// Whether two cell values are the same (numbers by value, text exactly).
    static bool same(const CellValue& a, const CellValue& b);

    /// A cell as the grid writes it: numbers invariant, null as "-".
    static std::string text(const CellValue& value);

    /// `input` as a value of `column`; false when it is not one (value is then
    /// null).
    static bool try_parse(const GridColumn& column, std::string_view input,
                          CellValue& value);

    /// A JSON value as a cell: text, a whole number (long long), a decimal
    /// (double), or null.
    static CellValue cell_of(const retroeng::JsonItem& value, CellKind kind);

    /// A cell as a JSON value.
    static retroeng::JsonItem json_of(const CellValue& cell);

private:
    class CellEdit;
    class RowEdit;

    static std::vector<Row> copy_rows(const std::vector<Row>& rows);
    static bool same_row(const Row& a, const Row& b);

    Row* find_row(const std::string& key);
    void put_cell(const std::string& key, int column, const CellValue& value);
    void put_row(const std::string& key, const std::optional<Row>& replacement);

    const TableSource* source_ = nullptr;
    std::optional<std::string> folder_;
    std::map<std::string, Row, std::less<>> base_;
    std::vector<Row> rows_;
    // The rows as last loaded or saved (dirty() compares with them).
    std::vector<Row> saved_;
};

}  // namespace skynet::editor
