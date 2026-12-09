#include "data/location_names.h"

#include <memory>
#include <utility>

#include "data/game_tables.h"

namespace skynet::data {

LocationNames::LocationNames(std::string prefix,
                             std::vector<data::LocationRow> rows)
    : prefix_(std::move(prefix)), rows_(std::move(rows)) {}

LocationNames LocationNames::empty() { return LocationNames("", {}); }

LocationNames LocationNames::load() {
    const std::shared_ptr<const data::LocationTable> table =
        data::GameTables::locations();
    if (!table) {
        return empty();
    }

    std::vector<data::LocationRow> rows = table->rows;
    return LocationNames(table->prefix, std::move(rows));
}

std::optional<std::string> LocationNames::name_of(int map) const {
    for (const data::LocationRow& row : rows_) {
        if (row.map == map) {
            return row.name;
        }
    }

    return std::nullopt;
}

std::optional<std::string> LocationNames::entered_line(int map) const {
    if (prefix_.empty()) {
        return std::nullopt;
    }

    const auto name = name_of(map);
    if (!name) {
        return std::nullopt;
    }

    return prefix_ + " " + *name;
}

}  // namespace skynet::data
