#pragma once

// Port of SkyNet.Edit/TableSources.cs: JsonTableSource, a keyed game table in
// the grid (editor-tools plan, T6).
//
// RetroEng.Content.ITableSource has no C++ counterpart, so TableSource below
// carries what the C# interface carried: the table's name and the path of its
// file, its columns, whether it takes new rows (CanAdd) and whether it writes
// at all, and the rows loaded from and saved into the save mod. The rows cross
// the interface as cells (TableGrid's Row), exactly as the C# interface's
// object?[] did; JsonTableSource turns them into and out of the engine's
// retroeng::JsonItem (RetroEng.Json does not exist in the C++ engine), using
// the skynet::data schema for the table. Its file is tables/<name>.json in the
// save mod's folder and holds only the rows that differ from the base, as the
// C# class's did:
//
//   { "table": "weapons", "rows": [ {"index": 1, "viewX": 156, ...} ] }
//
// The only C# member with no direct counterpart is the result type of a save
// (IReadOnlyList<string>), which is std::vector<std::string> here, and an
// InvalidDataException from a file the game would not read, which is a
// std::runtime_error (JsonDataException is one too) here.

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/game_tables.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"
#include "editor/table_grid.h"

namespace skynet::editor {

/// One table the grid edits: its columns, its rows as the layers under the
/// save mod give them (the base) and as the save mod's own file changes them,
/// and how the changed rows go back to that mod.
class TableSource {
public:
    virtual ~TableSource() = default;

    /// The table's name ("weapons"); the file it writes is the source's own.
    virtual const std::string& name() const = 0;

    /// The table's file in the mod `folder` (folder/tables/<name>.json).
    virtual std::string path_of(const std::string& folder) const = 0;

    virtual const std::vector<GridColumn>& columns() const = 0;

    /// Whether the grid may add rows (a robot type).
    virtual bool can_add() const = 0;

    /// Whether save() writes into a mod at all. The C# interface had no such
    /// member; a source kept in memory (the sound settings) returns false.
    virtual bool writable() const = 0;

    /// The rows under the save mod (`under`: every mounted mod but it) and the
    /// rows with the save mod's files in `folder` over them (nullopt: the
    /// base).
    virtual LoadedTable load(retroeng::VirtualFileSystem* under,
                             const std::optional<std::string>& folder) const = 0;

    /// Writes the rows that differ from `base_rows` into the mod `folder` and
    /// removes what the mod no longer needs; returns the files written or
    /// removed. A file the game would not read throws std::runtime_error
    /// before anything is written.
    virtual std::vector<std::string> save(
        const std::string& folder, const std::vector<Row>& base_rows,
        const std::vector<Row>& rows) const = 0;

    /// A new row copied from `from` under a free key; nullopt when the table
    /// takes none.
    virtual std::optional<Row> new_row(const Row& from,
                                       const std::vector<Row>& rows) const = 0;
};

namespace detail {

/// The C# Path.Combine for a folder and a relative path.
std::string combine_path(const std::string& folder, std::string_view relative);

/// Whether `path` is a file (C# File.Exists; a folder is not a file).
bool file_exists(const std::string& path);

/// The file's bytes as text; throws when it cannot be read.
std::string read_text_file(const std::string& path);

/// Writes `text` to `path`; throws when it cannot be written.
void write_text_file(const std::string& path, std::string_view text);

/// Creates `path`'s parent folder (C# Directory.CreateDirectory).
void create_parent_directory(const std::string& path);

/// Removes `path`; throws when it cannot be removed.
void remove_file(const std::string& path);

/// The kind a column with `value` in the file has: text, a decimal when the
/// number is not a whole one, else a whole number.
CellKind cell_kind_of(const retroeng::JsonItem& value);

/// The rows as the table file writes them: a header line, then one row a line
/// (as the shipped tables).
std::string write_table_json(std::string_view name,
                             const std::vector<GridColumn>& columns,
                             const std::vector<Row>& rows);

/// Whether two rows hold the same cells (TableGrid::same).
bool same_row(const Row& a, const Row& b);

}  // namespace detail

/// A keyed game table (skynet::data::TableSchema<std::vector<TRow>>) in the
/// grid: one column per row key of the file, the base read through the layers
/// under the save mod, the save mod's tables/name.json holding only the rows
/// that differ from it (docs/modding.md#tables).
template <typename TRow>
class JsonTableSource final : public TableSource {
public:
    using Table = data::TableFile<std::vector<TRow>>;
    using LoadFn = std::function<Table(retroeng::VirtualFileSystem*)>;
    using Hints = std::map<std::string, GridColumn, std::less<>>;

    /// `name` is the table (its file is tables/name.json); `schema` how its
    /// file reads and writes; `load` the table through some mods (the shipped
    /// or the game's own rows under them); `hints` the columns edited other
    /// than as their JSON value says (a combo, a decimal).
    JsonTableSource(std::string name,
                    const data::TableSchema<std::vector<TRow>>& schema,
                    LoadFn load, Hints hints = {});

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

    std::optional<Row> new_row(const Row& /*from*/,
                               const std::vector<Row>& /*rows*/) const override {
        return std::nullopt;
    }

private:
    std::vector<Row> cells_of(const Table& table) const;

    std::string name_;
    const data::TableSchema<std::vector<TRow>>* schema_ = nullptr;
    LoadFn load_;
    Hints hints_;
    std::vector<GridColumn> columns_;
};

template <typename TRow>
JsonTableSource<TRow>::JsonTableSource(
    std::string name, const data::TableSchema<std::vector<TRow>>& schema,
    LoadFn load, Hints hints)
    : name_(std::move(name)),
      schema_(&schema),
      load_(std::move(load)),
      hints_(std::move(hints)) {
    const Table table = load_(nullptr);
    retroeng::JsonItem written = schema_->write(table);
    const std::vector<retroeng::JsonPtr>& first_rows =
        written.member("rows").items();
    if (first_rows.empty()) {
        throw std::runtime_error("Table " + name_ +
                                 ": no rows to take its columns from");
    }

    for (const retroeng::JsonMember& member : first_rows.front()->members()) {
        const auto hint = hints_.find(member.first);
        columns_.push_back(hint != hints_.end()
                               ? hint->second
                               : GridColumn(member.first,
                                            detail::cell_kind_of(*member.second)));
    }
}

template <typename TRow>
std::string JsonTableSource<TRow>::path_of(const std::string& folder) const {
    return detail::combine_path(folder, data::GameTables::path_of(name_));
}

template <typename TRow>
LoadedTable JsonTableSource<TRow>::load(
    retroeng::VirtualFileSystem* under,
    const std::optional<std::string>& folder) const {
    const Table table = load_(under);
    Table own = table;
    if (folder) {
        const std::string file = path_of(*folder);
        if (detail::file_exists(file)) {
            own = schema_->apply(table, retroeng::JsonItem::parse(
                                            detail::read_text_file(file)));
        }
    }
    return LoadedTable{cells_of(table), cells_of(own)};
}

template <typename TRow>
std::vector<std::string> JsonTableSource<TRow>::save(
    const std::string& folder, const std::vector<Row>& base_rows,
    const std::vector<Row>& rows) const {
    const std::string path = path_of(folder);
    std::map<std::string, const Row*, std::less<>> under;
    for (const Row& base_row : base_rows) {
        const std::string key = TableGrid::key_of(base_row);
        if (!under.emplace(key, &base_row).second) {
            throw std::runtime_error("Table " + name_ +
                                     ": duplicate row key " + key);
        }
    }

    std::vector<Row> changed;
    for (const Row& row : rows) {
        const auto found = under.find(TableGrid::key_of(row));
        if (found == under.end() || !detail::same_row(*found->second, row)) {
            changed.push_back(row);
        }
    }

    const std::string relative = data::GameTables::path_of(name_);
    if (changed.empty()) {
        if (!detail::file_exists(path)) {
            return {};
        }
        detail::remove_file(path);
        return {relative + " (removed)"};
    }

    const std::string bytes = detail::write_table_json(name_, columns_, changed);
    // What the game would read: the same rows over the base, or the error
    // before any file changes.
    schema_->apply(load_(nullptr), retroeng::JsonItem::parse(bytes));
    detail::create_parent_directory(path);
    detail::write_text_file(path, bytes);
    return {relative};
}

template <typename TRow>
std::vector<Row> JsonTableSource<TRow>::cells_of(const Table& table) const {
    retroeng::JsonItem written = schema_->write(table);
    const std::vector<retroeng::JsonPtr>& items =
        written.member("rows").items();
    std::vector<Row> rows;
    rows.reserve(items.size());
    for (const retroeng::JsonPtr& item : items) {
        Row row;
        row.reserve(columns_.size());
        for (const GridColumn& column : columns_) {
            row.push_back(
                TableGrid::cell_of(item->member(column.key), column.kind));
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

/// Cells compared as TableGrid::same does (the C# IEqualityComparer).
struct CellComparer {
    bool operator()(const CellValue& a, const CellValue& b) const;
    std::size_t operator()(const CellValue& value) const;

    static const CellComparer& instance();
};

}  // namespace skynet::editor
