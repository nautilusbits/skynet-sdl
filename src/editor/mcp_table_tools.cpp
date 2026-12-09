#include "editor/mcp_table_tools.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/editor/mcp_result.h"
#include "editor/editor_assets.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/mcp_args.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_registrar.h"
#include "editor/mcp_text.h"
#include "editor/save_slot.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"

namespace skynet::editor {

namespace {

using mcp_args::flag;
using mcp_args::opt_int;
using mcp_args::opt_text;
using mcp_args::text;
using mcp_text::contains_ci;
using mcp_text::iequals;
using mcp_text::joined;
using mcp_text::lower_ascii;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

const char* cell_kind_lower(CellKind kind) {
    switch (kind) {
        case CellKind::Int:
            return "int";
        case CellKind::Float:
            return "float";
        case CellKind::Text:
            return "text";
        case CellKind::Choice:
            return "choice";
    }
    return "int";
}

// The enum's name, as C#'s ToString gives it in a message.
const char* cell_kind_name(CellKind kind) {
    switch (kind) {
        case CellKind::Int:
            return "Int";
        case CellKind::Float:
            return "Float";
        case CellKind::Text:
            return "Text";
        case CellKind::Choice:
            return "Choice";
    }
    return "Int";
}

int column_index(TableGrid& grid, const std::string& key) {
    const std::vector<GridColumn>& columns = grid.columns();
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (iequals(columns[i].key, key)) {
            return static_cast<int>(i);
        }
    }
    std::vector<std::string> names;
    for (const GridColumn& column : columns) {
        names.push_back(column.key);
    }
    throw std::runtime_error(grid.source().name() + " has no column " + key +
                             ": " + joined(names, ", "));
}

}  // namespace

McpTableTools::McpTableTools(EditorSession& session, SaveSlot& save_slot,
                             EditorAssets& assets, EditorTables& tables,
                             McpCalls& calls)
    : session_(session),
      save_slot_(save_slot),
      assets_(assets),
      tables_(tables),
      calls_(calls) {}

void McpTableTools::add_to(McpRegistrar& to) {
    to.tool(
        "table_list",
        "The game tables the Tables window edits: rows, rows changed against "
        "the base, unsaved.",
        {}, [this](const JsonItem&) { return list(); });

    to.tool(
        "table_get",
        "A table's columns (kind, choices) and rows: one row, the rows a "
        "filter matches, or the changed ones.",
        {{"table", "string", "the table (table_list names them)", true},
         {"key", "string", "one row", false},
         {"filter", "string", "rows whose cells hold this text", false},
         {"changed", "boolean", "only rows that differ from the base", false},
         {"limit", "integer", "most rows (default 50)", false}},
        [this](const JsonItem& a) { return get(a); });

    to.tool("table_set",
            "Sets a cell (Tables window, Edit > Undo): one undo step; save "
            "writes the changed rows into the save mod (pick it first: "
            "save_target).",
            {{"table", "string", "the table (table_list names them)", true},
             {"key", "string", "the row's key (column 0)", true},
             {"column", "string", "the column's key", true},
             {"value", "string",
              "the value: a number, text, or a choice's label (\"-\": none)",
              true}},
            [this](const JsonItem& a) { return set(a); });

    to.tool("table_add",
            "Adds a row copied from another under a free key (a robot type: a "
            "new type over the same base): one undo step.",
            {{"table", "string", "the table (table_list names them)", true},
             {"from", "string", "the row copied", true}},
            [this](const JsonItem& a) { return add_row(a); });

    to.tool("table_revert",
            "Puts a row (or one cell) back to the base: one undo step.",
            {{"table", "string", "the table (table_list names them)", true},
             {"key", "string", "the row's key (column 0)", true},
             {"column", "string", "only this cell", false}},
            [this](const JsonItem& a) { return revert(a); });
}

McpResult McpTableTools::list() {
    TablesWindow* const tables = assets_.tables_window();
    if (tables == nullptr) {
        throw std::runtime_error("No game tables");
    }
    JsonItem list = JsonItem::new_array();
    for (const std::string& name : tables_.names()) {
        TableGrid* const grid = tables->grid(name);
        JsonItem row = JsonItem::new_object();
        row.add("name", name);
        if (grid != nullptr) {
            row.add("rows", static_cast<int>(grid->rows().size()));
            row.add("changed", grid->changed_rows());
            row.add("unsaved", grid->dirty());
        } else {
            row.add("error", "does not read");
        }
        list.add(std::move(row));
    }
    JsonItem result = JsonItem::new_object();
    result.add("saveMod", JsonItem::string_value(save_slot_.name()));
    result.add("tables", std::move(list));
    return McpResult::json(std::move(result));
}

McpResult McpTableTools::get(const JsonItem& a) {
    TableGrid& grid = table_of(a);
    const std::optional<std::string> key = opt_text(a, "key");
    const bool changed_only = flag(a, "changed");
    const std::string filter =
        lower_ascii(opt_text(a, "filter").value_or(std::string()));

    const std::vector<GridColumn>& columns = grid.columns();
    JsonItem column_list = JsonItem::new_array();
    for (const GridColumn& column : columns) {
        JsonItem row = JsonItem::new_object();
        row.add("key", column.key);
        row.add("kind", cell_kind_lower(column.kind));
        row.add("readOnly", column.read_only);
        if (!column.choices.empty() && column.choices.size() <= 64) {
            JsonItem choices = JsonItem::new_array();
            for (const GridChoice& choice : column.choices) {
                choices.add(choice.label);
            }
            row.add("choices", std::move(choices));
        }
        column_list.add(std::move(row));
    }

    std::vector<const Row*> found;
    for (const Row& row : grid.rows()) {
        if (key && TableGrid::key_of(row) != *key) {
            continue;
        }
        if (changed_only && !grid.row_changed(row)) {
            continue;
        }
        if (!filter.empty()) {
            bool has = false;
            for (const CellValue& cell : row) {
                if (contains_ci(TableGrid::text(cell), filter)) {
                    has = true;
                    break;
                }
            }
            if (!has) {
                continue;
            }
        }
        found.push_back(&row);
    }

    const int limit = std::max(0, opt_int(a, "limit").value_or(50));
    const bool truncated = static_cast<int>(found.size()) > limit;
    JsonItem rows = JsonItem::new_array();
    for (int i = 0; i < static_cast<int>(found.size()) && i < limit; ++i) {
        const Row& row = *found[static_cast<std::size_t>(i)];
        JsonItem item = JsonItem::new_object();
        for (std::size_t c = 0; c < columns.size() && c < row.size(); ++c) {
            item.add(columns[c].key, TableGrid::json_of(row[c]));
        }
        item.add("changed", grid.row_changed(row));
        rows.add(std::move(item));
    }

    JsonItem result = JsonItem::new_object();
    result.add("table", grid.source().name());
    result.add("columns", std::move(column_list));
    result.add("matched", static_cast<int>(found.size()));
    result.add("truncated", truncated);
    result.add("rows", std::move(rows));
    return McpResult::json(std::move(result));
}

McpResult McpTableTools::set(const JsonItem& a) {
    const int column = column_index(table_of(a), text(a, "column"));
    const std::string key = text(a, "key");
    const JsonItem& value = a.member("value");
    std::string input;
    if (value.try_string(input)) {
        // The text as given.
    } else if (value.kind() == retroeng::JsonKind::Null) {
        input = "-";
    } else {
        input = value.number_text();
    }
    return table_edit(a, [this, key, column, input](TableGrid& grid) {
        CellValue parsed;
        const GridColumn& cell =
            grid.columns()[static_cast<std::size_t>(column)];
        if (!TableGrid::try_parse(cell, input, parsed)) {
            throw std::runtime_error(input + " is not a " +
                                     cell_kind_name(cell.kind) + " value");
        }
        return grid.set(session_.history(), key, column, parsed);
    });
}

McpResult McpTableTools::add_row(const JsonItem& a) {
    const std::string from = text(a, "from");
    return table_edit(a, [this, from](TableGrid& grid) {
        const std::optional<std::string> key =
            grid.add_row(session_.history(), from);
        return key ? "row " + *key + " added"
                   : std::string("takes no new rows");
    });
}

McpResult McpTableTools::revert(const JsonItem& a) {
    const std::string key = text(a, "key");
    const std::optional<std::string> column = opt_text(a, "column");
    if (column) {
        const int index = column_index(table_of(a), *column);
        return table_edit(a, [this, key, index](TableGrid& grid) {
            return grid.revert_cell(session_.history(), key, index);
        });
    }
    return table_edit(a, [this, key](TableGrid& grid) {
        return grid.revert_row(session_.history(), key);
    });
}

TableGrid& McpTableTools::table_of(const JsonItem& a) {
    TablesWindow* const tables = assets_.tables_window();
    const std::string name = text(a, "table");
    TableGrid* const grid = tables != nullptr ? tables->grid(name) : nullptr;
    if (grid == nullptr) {
        throw std::runtime_error("No table " + name + " (table_list)");
    }
    return *grid;
}

McpResult McpTableTools::table_edit(
    const JsonItem& a, const std::function<std::string(TableGrid&)>& edit) {
    TableGrid& grid = table_of(a);
    return calls_.edited(
        [&grid, edit]() { return McpCalls::said(edit(grid)); });
}

}  // namespace skynet::editor
