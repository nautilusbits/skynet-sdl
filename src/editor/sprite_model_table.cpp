#include "editor/sprite_model_table.h"

#include <functional>
#include <iterator>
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
#include "assets/mods/sprite_models.h"

namespace skynet::editor {

SpriteModelSource::SpriteModelSource()
    : name_(data::table_names::sprite_models) {
    columns_.push_back(GridColumn(sprite, CellKind::Text, {}, true));
    columns_.push_back(GridColumn(model, CellKind::Text));
    columns_.push_back(GridColumn("scale", CellKind::Float));
    columns_.push_back(GridColumn("yaw", CellKind::Float));
    columns_.push_back(GridColumn("spin", CellKind::Float));
    columns_.push_back(GridColumn("bob", CellKind::Float));
    columns_.push_back(GridColumn("offsetY", CellKind::Float));
}

Row SpriteModelSource::cells(const data::SpriteModelRow& row) {
    return Row{row.sprite,  row.model, row.scale, row.yaw,
               row.spin,    row.bob,   row.offset_y};
}

std::vector<Row> SpriteModelSource::cells_of(
    const std::vector<data::SpriteModelRow>& rows) {
    std::vector<Row> out;
    out.reserve(rows.size());
    for (const data::SpriteModelRow& row : rows) {
        out.push_back(cells(row));
    }
    return out;
}

int SpriteModelSource::column_of(std::string_view key) {
    static constexpr const char* keys[] = {
        sprite, model, "scale", "yaw", "spin", "bob", "offsetY",
    };
    for (int i = 0; i < static_cast<int>(std::size(keys)); ++i) {
        if (key == keys[i]) {
            return i;
        }
    }
    return -1;
}

Row SpriteModelSource::new_row(const std::string& sprite_key,
                               const std::string& model_name) {
    return Row{sprite_key, model_name, 0.0, 0.0, 0.0, 0.0, 0.0};
}

std::string SpriteModelSource::path_of(const std::string& folder) const {
    return detail::combine_path(folder, data::GameTables::path_of(name_));
}

LoadedTable SpriteModelSource::load(
    retroeng::VirtualFileSystem* under,
    const std::optional<std::string>& folder) const {
    const data::TableFile<std::vector<data::SpriteModelRow>> table =
        data::GameTables::layer(name_, data::table_schemas::sprite_models(),
                                mods::SpriteModels::base(), under);
    data::TableFile<std::vector<data::SpriteModelRow>> own = table;
    if (folder) {
        const std::string file = path_of(*folder);
        if (detail::file_exists(file)) {
            own = data::table_schemas::sprite_models().apply(
                table, retroeng::JsonItem::parse(detail::read_text_file(file)));
        }
    }

    LoadedTable loaded;
    loaded.base = cells_of(table.rows);
    loaded.rows = cells_of(own.rows);
    return loaded;
}

std::vector<std::string> SpriteModelSource::save(
    const std::string& folder, const std::vector<Row>& base_rows,
    const std::vector<Row>& rows) const {
    const std::string relative = data::GameTables::path_of(name_);
    const std::string path = path_of(folder);

    std::map<std::string, const Row*, std::less<>> under;
    for (const Row& base_row : base_rows) {
        under.emplace(TableGrid::key_of(base_row), &base_row);
    }

    std::vector<Row> changed;
    for (const Row& row : rows) {
        const auto found = under.find(TableGrid::key_of(row));
        if (found == under.end() || !detail::same_row(*found->second, row)) {
            changed.push_back(row);
        }
    }

    if (changed.empty()) {
        if (!detail::file_exists(path)) {
            return {};
        }
        detail::remove_file(path);
        return {relative + " (removed)"};
    }

    // One row a line, as the other table files; checked as the game reads it
    // before anything is written.
    const std::string bytes =
        detail::write_table_json(name_, columns_, changed);
    try {
        const data::TableFile<std::vector<data::SpriteModelRow>> read =
            data::table_schemas::sprite_models().apply(
                mods::SpriteModels::base(),
                retroeng::JsonItem::parse(bytes));
        for (const data::SpriteModelRow& row : read.rows) {
            int sprite_index = 0;
            if (!mods::SpriteModels::try_key(row.sprite, sprite_index)) {
                throw std::runtime_error("sprite \"" + row.sprite +
                                         "\" is not BANK/RECORD");
            }
        }
    } catch (const retroeng::JsonDataException& error) {
        throw std::runtime_error("Table " + name_ + ": " + error.what());
    }

    detail::create_parent_directory(path);
    detail::write_text_file(path, bytes);
    return {relative};
}

std::optional<Row> SpriteModelSource::new_row(const Row&,
                                             const std::vector<Row>&) const {
    return std::nullopt;
}

}  // namespace skynet::editor
