#include "editor/robot_type_edits.h"

#include <cctype>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

#include "editor/edit_document.h"
#include "editor/editor_world.h"
#include "assets/mods/map_layer.h"

namespace skynet::editor {

namespace {

constexpr const char* model = "model";
constexpr const char* comment = "comment";

long long whole(const CellValue& value) {
    if (const long long* number = std::get_if<long long>(&value)) {
        return *number;
    }
    if (const double* real = std::get_if<double>(&value)) {
        return static_cast<long long>(*real);
    }
    return 0;
}

/// A model file's name ("FLENCER.3D" -> "flencer"); "" when none.
std::string name_of(const CellValue& value) {
    const std::string* file = std::get_if<std::string>(&value);
    if (file == nullptr || file->empty()) {
        return "";
    }
    std::string name =
        std::filesystem::path(*file).stem().string();
    for (char& c : name) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return name;
}

/// Edits already done on a scratch stack: redone and undone together.
class Replay final : public retroeng::editor::UndoCommand {
public:
    explicit Replay(std::shared_ptr<retroeng::editor::UndoStack> scratch)
        : scratch_(std::move(scratch)) {}

    std::string label() const override { return "Make unique"; }

    void do_it() override {
        while (scratch_->redo()) {
        }
    }

    void undo() override {
        while (scratch_->undo()) {
        }
    }

    bool try_merge(const retroeng::editor::UndoCommand&) override {
        return false;
    }

private:
    std::shared_ptr<retroeng::editor::UndoStack> scratch_;
};

}  // namespace

const std::vector<std::string>& RobotTypeEdits::shown() {
    static const std::vector<std::string> keys = {
        "model",    "look",     "state",        "hitPoints", "speed",
        "near",     "turn",     "range",        "altitude",  "forwardSpeed",
        "fireAmmo", "fireRate", "fireRange",    "fireSpeed", "engineSound",
    };
    return keys;
}

std::string RobotTypeEdits::key(int type) {
    return std::to_string(type);
}

int RobotTypeEdits::column(const TableGrid& grid, std::string_view column_key) {
    const std::vector<GridColumn>& columns = grid.columns();
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (columns[i].key == column_key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::vector<DetailChoice> RobotTypeEdits::choices(const TableGrid& grid) {
    const int model_column = column(grid, model);
    std::vector<DetailChoice> choices;
    if (model_column < 0) {
        return choices;
    }
    for (const Row& row : grid.rows()) {
        const std::string name = name_of(row[static_cast<std::size_t>(model_column)]);
        if (name.empty()) {
            continue;
        }
        const int type = static_cast<int>(whole(row[0]));
        choices.push_back(DetailChoice{type, std::to_string(type) + " " + name});
    }
    return choices;
}

std::string RobotTypeEdits::name(const TableGrid& grid, int type) {
    const Row* row = grid.row(key(type));
    const int model_column = column(grid, model);
    if (row == nullptr || model_column < 0) {
        return "";
    }
    return name_of((*row)[static_cast<std::size_t>(model_column)]);
}

std::optional<std::string> RobotTypeEdits::model_file(const TableGrid& grid,
                                                      int type) {
    const Row* row = grid.row(key(type));
    const int model_column = column(grid, model);
    if (row == nullptr || model_column < 0) {
        return std::nullopt;
    }
    const std::string* file =
        std::get_if<std::string>(&(*row)[static_cast<std::size_t>(model_column)]);
    if (file == nullptr || file->empty()) {
        return std::nullopt;
    }
    return *file;
}

std::string RobotTypeEdits::set(TableGrid& grid,
                                retroeng::editor::UndoStack& history, int type,
                                const std::string& column_key, CellValue value) {
    const int index = column(grid, column_key);
    if (index < 0) {
        return "robots: no key " + column_key;
    }
    return grid.set(history, key(type), index, std::move(value));
}

int RobotTypeEdits::make_unique(EditDocument& doc, TableGrid& grid,
                                const std::string& layer, int entity) {
    const formats::MapFile& map = doc.map(layer);
    const formats::MapEntity* found = map.try_get_entity_at(entity);
    if (found == nullptr ||
        EditorWorld::kind_of(*found) != EntityKind::Robot) {
        throw mods::MapLayerException("@" + std::to_string(entity) +
                                            " is no robot");
    }

    // The row added on a scratch stack, then replayed as part of the layer's
    // step.
    const std::shared_ptr<retroeng::editor::UndoStack> scratch =
        std::make_shared<retroeng::editor::UndoStack>();
    const std::optional<std::string> added =
        grid.add_row(*scratch, key(found->enemy_type));
    if (!added) {
        throw mods::MapLayerException(
            "type " + std::to_string(found->enemy_type) +
            ": no free robot type (or no such row)");
    }

    const int type = std::stoi(*added);
    const int comment_column = column(grid, comment);
    if (comment_column >= 0) {
        grid.set(*scratch, *added, comment_column,
                 CellValue{"unique copy of type " +
                           std::to_string(found->enemy_type) + " for " + layer +
                           " @" + std::to_string(entity)});
    }

    doc.group(
        "Make unique",
        [&doc, &layer, entity, type] {
            std::map<std::string, int> fields;
            fields["enemy"] = type;
            doc.set_fields(layer, entity, fields);
        },
        std::make_unique<Replay>(scratch));
    doc.end_drag();
    return type;
}

}  // namespace skynet::editor
