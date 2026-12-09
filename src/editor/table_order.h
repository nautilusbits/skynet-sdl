#pragma once

// The rows a Tables view shows: filtered by text and "changed only", sorted
// by one column (TablesWindow draws them).

#include <string>
#include <vector>

#include "editor/table_grid.h"

namespace skynet::editor {

enum class SortOrder { Ascending, Descending };

/// What the view shows; sort_column out of range: the file's order.
struct RowOrder {
    std::string filter;
    bool changed_only = false;
    int sort_column = 0;
    SortOrder order = SortOrder::Ascending;
};

/// The rows of `grid` the view shows, in its order.
std::vector<const Row*> ordered_rows(const TableGrid& grid, const RowOrder& order);

}  // namespace skynet::editor
