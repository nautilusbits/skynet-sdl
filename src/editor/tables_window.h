#pragma once

// Port of SkyNet.Edit/TablesWindow.cs (editor-tools plan, T6): one game table
// at a time as a grid, rows x columns, sortable, each cell edited as its kind
// (a number, text, a combo of names). Cells that differ from the base (the
// layers under the save mod) are amber; a right click reverts a cell or its
// row. Edits are steps of the editor's undo stack; Save writes the changed
// rows into the save mod. The table.* commands do the same.
//
//   [weapons v] [Save] [Revert row] [Revert cell] [Add row]  filter  changed only
//   index ^ | viewX | ammo         | speed | ...
//   1 UZI   | 156   | 0 hitscan 10 | 4500  |
//
// The base is read through a VFS of the mounted mods without the save mod,
// made anew for each grid as the C# class did. It shares their mounts and is
// never disposed (the C++ VFS destructor would dispose the shared mounts,
// closing ModContent's ZIP handles).

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/table_grid.h"
#include "editor/table_sources.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::editor {

class TablesWindow {
public:
    /// The window's title.
    static constexpr const char* title = "Tables";

    /// `sources` the tables (the first shown), `history` the editor's undo
    /// stack, `folder` the save mod's folder (nullopt: none chosen).
    TablesWindow(std::vector<std::unique_ptr<TableSource>> sources,
                 std::function<retroeng::editor::UndoStack&()> history,
                 std::function<std::optional<std::string>()> folder);

    /// Raised after a save wrote files (the app mounts the mod again).
    std::function<void()> saved;

    /// Raised when a grid's rows changed (an edit, its undo or redo) or were
    /// saved.
    std::function<void(TableGrid&)> edited;

    /// Raised when a command shows a table (the app opens the window).
    std::function<void()> shown;

    /// The table shown.
    const std::string& table() const { return table_; }

    /// Whether any grid holds an edit not saved.
    bool dirty() const;

    /// The grid of table `name`, read again when the save mod or the mounted
    /// mods changed (and it holds no unsaved edit); null for no such table or a
    /// file that does not read.
    TableGrid* grid(const std::string& name);

    /// Shows table `name`; false when there is none.
    bool show(const std::string& name);

    /// Shows table `name` with row `key` selected and scrolled to; false when
    /// there is none.
    bool show(const std::string& name, const std::string& key);

    /// Saves every grid with unsaved edits into the save mod; returns what was
    /// done.
    std::string save();

    /// Adds the table.* commands to `registry`.
    void register_commands(retroeng::commands::CommandRegistry& registry);

    /// Draws the window; `open` goes false when it was closed.
    void draw(bool& open);

private:
    struct Entry {
        std::string name;
        std::unique_ptr<TableGrid> grid;
    };

    Entry* find_entry(const std::string& name);
    const TableSource* source_of(const std::string& name) const;
    retroeng::editor::UndoStack& history();
    std::optional<std::string> target_folder() const;

    /// The VFS the base is read through: a new one over `files`' mounts
    /// without the save mod's, never destroyed (see the file comment).
    retroeng::VirtualFileSystem* under(
        const std::shared_ptr<retroeng::VirtualFileSystem>& files,
        const std::optional<std::string>& target);

    std::string with_grid(
        const retroeng::commands::CommandArgs& args,
        const std::function<std::string(TableGrid&, const Row&)>& run);
    static int column_of(TableGrid& grid, const std::string& key);
    static std::string cell(TableGrid& grid, const Row& row,
                            const std::string& column);

    void toolbar(TableGrid* grid);
    void sheet(TableGrid& grid);
    /// The rows shown: filtered, then sorted by the header's column.
    std::vector<const Row*> ordered(TableGrid& grid);
    void cell(TableGrid& grid, const Row& row, const std::string& key, int c);
    void edit(TableGrid& grid, const GridColumn& column,
              const std::string& key, int c, const CellValue& value);

    std::vector<std::unique_ptr<TableSource>> sources_;
    std::function<retroeng::editor::UndoStack&()> history_;
    std::function<std::optional<std::string>()> folder_;
    std::vector<Entry> entries_;

    /// The mounted mods the grids' bases were read through (a remount reads
    /// them again), compared by identity only.
    const void* files_ = nullptr;
    /// The mods under the save mod when the grids' bases were read ("name@
    /// priority|..."): a different set reads them again.
    std::string under_key_;

    std::string table_;
    std::optional<std::string> selected_key_;
    int selected_column_ = -1;
    std::string filter_;
    char filter_text_[65] = "";
    bool changed_only_ = false;
    int sort_column_ = 0;
    bool sort_ascending_ = true;
    /// The row the next draw scrolls to (show() with a key).
    std::optional<std::string> scroll_to_;
};

}  // namespace skynet::editor
