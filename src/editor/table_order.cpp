#include "editor/table_order.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <variant>

namespace skynet::editor {

namespace {

std::string lower_ascii(std::string_view text) {
    std::string lower(text);
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lower;
}

bool contains_ignore_case(std::string_view text, std::string_view needle) {
    return lower_ascii(text).find(lower_ascii(needle)) != std::string::npos;
}

/// The C# CellOrder: null first, numbers by value before text, text ordinal.
int cell_order(const CellValue& left, const CellValue& right) {
    if (std::holds_alternative<std::monostate>(left)) {
        return std::holds_alternative<std::monostate>(right) ? 0 : -1;
    }
    if (std::holds_alternative<std::monostate>(right)) {
        return 1;
    }
    if (const std::string* a = std::get_if<std::string>(&left)) {
        if (const std::string* b = std::get_if<std::string>(&right)) {
            const int compared = a->compare(*b);
            return compared < 0 ? -1 : compared > 0 ? 1 : 0;
        }
        return 1;
    }
    if (std::holds_alternative<std::string>(right)) {
        return -1;
    }
    const auto number = [](const CellValue& value) {
        if (const long long* whole = std::get_if<long long>(&value)) {
            return static_cast<double>(*whole);
        }
        return *std::get_if<double>(&value);
    };
    const double a = number(left);
    const double b = number(right);
    return a < b ? -1 : a > b ? 1 : 0;
}

/// Whether any cell's label holds `filter` (case ignored).
bool matches(const std::vector<GridColumn>& columns, const Row& row,
             const std::string& filter) {
    for (std::size_t i = 0; i < columns.size() && i < row.size(); ++i) {
        if (contains_ignore_case(columns[i].label(row[i]), filter)) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::vector<const Row*> ordered_rows(const TableGrid& grid, const RowOrder& order) {
    const std::vector<GridColumn>& columns = grid.columns();
    std::vector<const Row*> rows;
    for (const Row& row : grid.rows()) {
        if (order.changed_only && !grid.row_changed(row)) {
            continue;
        }
        if (!order.filter.empty() && !matches(columns, row, order.filter)) {
            continue;
        }
        rows.push_back(&row);
    }

    if (order.sort_column < 0 || order.sort_column >= static_cast<int>(columns.size())) {
        return rows;
    }

    const std::size_t column = static_cast<std::size_t>(order.sort_column);
    std::stable_sort(rows.begin(), rows.end(), [column](const Row* left, const Row* right) {
        return cell_order(left->at(column), right->at(column)) < 0;
    });
    if (order.order == SortOrder::Descending) {
        std::reverse(rows.begin(), rows.end());
    }
    return rows;
}

}  // namespace skynet::editor
