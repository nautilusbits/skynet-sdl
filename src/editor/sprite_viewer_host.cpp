#include "editor/sprite_viewer_host.h"

#include <exception>
#include <utility>
#include <variant>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/world_definition.h"
#include "assets/mods/sprite_models.h"
#include "data/table_rows.h"
#include "editor/asset_actions.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_window.h"
#include "editor/mission_opener.h"
#include "editor/mod_mounts.h"
#include "editor/model_replace.h"
#include "editor/save_slot.h"
#include "editor/selection.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"
#include "formats/map_file.h"

namespace skynet::editor {

namespace {

double cell_number(const CellValue& value) {
    if (const double* number = std::get_if<double>(&value)) {
        return *number;
    }
    if (const long long* whole = std::get_if<long long>(&value)) {
        return static_cast<double>(*whole);
    }
    if (const std::string* text = std::get_if<std::string>(&value)) {
        try {
            return std::stod(*text);
        } catch (const std::exception&) {
            return 0.0;
        }
    }
    return 0.0;
}

std::string cell_text(const CellValue& value) {
    if (const std::string* text = std::get_if<std::string>(&value)) {
        return *text;
    }
    return TableGrid::text(value);
}

std::optional<data::SpriteModelRow> sprite_row_of(const Row& row) {
    if (row.size() < 7) {
        return std::nullopt;
    }
    data::SpriteModelRow value;
    value.sprite = cell_text(row[0]);
    value.model = cell_text(row[1]);
    value.scale = cell_number(row[2]);
    value.yaw = cell_number(row[3]);
    value.spin = cell_number(row[4]);
    value.bob = cell_number(row[5]);
    value.offset_y = cell_number(row[6]);
    return value;
}

}  // namespace

SpriteViewerHost::SpriteViewerHost(
    EditorSession& session, Selection& selection, SaveSlot& save_slot,
    ModMounts& mods, MissionOpener& opener, EditorWindow& window,
    EditorTables& tables, AssetActions& assets,
    retroeng::commands::CommandRegistry& commands)
    : session_(session),
      selection_(selection),
      save_slot_(save_slot),
      mods_(mods),
      opener_(opener),
      window_(window),
      tables_(tables),
      assets_(assets),
      commands_(commands) {}

std::string SpriteViewerHost::sprite_model(const std::string& sprite,
                                           const std::string& glb) {
    int index = 0;
    if (!mods::SpriteModels::try_key(sprite, index)) {
        throw retroeng::commands::CommandUsageException(
            sprite + " is not BANK/RECORD (214/007)");
    }

    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder || tables_.window() == nullptr) {
        return "No mod to write to (File > Save As picks one)";
    }
    TableGrid* grid = tables_.window()->grid(data::table_names::sprite_models);
    if (grid == nullptr) {
        return sprite + ": " + data::table_names::sprite_models +
               " does not read (see the log)";
    }

    std::string said;
    std::string model;
    try {
        const std::pair<std::string, std::string> done =
            ModelReplace::sprite(*grid, session_.history(), *folder,
                                 mods::SpriteModels::key_of(index), glb);
        said = done.first;
        model = done.second;
    } catch (const std::exception& error) {
        return sprite + ": not replaced (" + error.what() + ")";
    }

    // Mounted again so the mods' files hold the model (the Model Viewer reads
    // it there).
    mods_.mount_save_mod();
    const std::string key = mods::SpriteModels::key_of(index);
    tables_.window()->show(data::table_names::sprite_models, key);
    return said + " -> " + mods::SpriteModels::folder + model +
           "; Tables > Save writes it";
}

std::string SpriteViewerHost::sprite_uses(const std::string& sprite) {
    int index = 0;
    if (!mods::SpriteModels::try_key(sprite, index)) {
        throw retroeng::commands::CommandUsageException(
            sprite + " is not BANK/RECORD (214/007)");
    }

    const std::optional<std::string> item = SpriteUsage::item(index);
    std::string lines = mods::SpriteModels::key_of(index) + ": " +
                        (item ? *item : std::string("no pickup item"));

    const std::optional<std::vector<OutlinerItem>> found = uses(index);
    if (!found) {
        lines += "\nno mission open";
        return lines;
    }

    lines +=
        "\n" + std::to_string(found->size()) + " entities on the open mission";
    for (const OutlinerItem& use : *found) {
        lines += "\n  " + use.instance + " @" + std::to_string(use.entity);
    }
    return lines;
}

std::optional<std::vector<OutlinerItem>> SpriteViewerHost::uses(int sprite) {
    if (!session_.world()) {
        return std::nullopt;
    }

    std::vector<std::pair<std::string, const formats::MapFile*>> maps;
    for (const retroeng::WorldInstance& instance :
         session_.world()->world().instances()) {
        maps.emplace_back(instance.id, session_.world()->map(instance.id));
    }
    return SpriteUsage::uses(maps, sprite);
}

void SpriteViewerHost::jump_to(const OutlinerItem& item) {
    selection_.select(item);
    opener_.fly_to(item);
}

std::optional<data::SpriteModelRow> SpriteViewerHost::mapped(
    const std::string& key) {
    if (!tables_.window()) {
        return std::nullopt;
    }
    TableGrid* grid = tables_.window()->grid(data::table_names::sprite_models);
    if (grid == nullptr) {
        return std::nullopt;
    }
    const Row* row = grid->row(key);
    if (row == nullptr) {
        return std::nullopt;
    }
    return sprite_row_of(*row);
}

std::optional<std::string> SpriteViewerHost::save_mod() {
    if (!save_slot_.folder()) {
        return std::nullopt;
    }
    return save_slot_.name();
}

void SpriteViewerHost::replace_sprite(const std::string& key) {
    window_.dialogs().open_file(
        window_.window(), std::nullopt,
        [this, key](std::optional<std::string> picked) {
            if (picked) {
                assets_.run_command("sprite.model " + key + " \"" + *picked +
                                    "\"");
            }
        },
        std::optional<std::string>("Replace sprite " + key +
                                   " with a 3D model (.glb)"));
}

void SpriteViewerHost::edit_row(const std::string& key) {
    if (tables_.window()) {
        tables_.window()->show(data::table_names::sprite_models, key);
    }
}

void SpriteViewerHost::register_commands() {
    commands_.add(
        "sprite.model", "sprite.model <bank/record> <file.glb>",
        [this](const retroeng::commands::CommandArgs& args) {
            return sprite_model(args.word(0), args.word(1));
        },
        "draws the sprite as that .glb in the enhanced look: copies it into the "
        "save mod's models/sprites/, sets its sprite_models row (Tables > Save "
        "writes it)");
    commands_.add(
        "sprite.uses", "sprite.uses <bank/record>",
        [this](const retroeng::commands::CommandArgs& args) {
            return sprite_uses(args.word(0));
        },
        "the sprite's pickup item and the open mission's entities drawn as it");
}

}  // namespace skynet::editor
