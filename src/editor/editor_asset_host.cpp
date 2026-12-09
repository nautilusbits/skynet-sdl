#include "editor/editor_asset_host.h"

#include <utility>

#include "data/game_tables.h"
#include "editor/editor_viewers.h"
#include "editor/model_viewer.h"
#include "editor/robot_table_source.h"
#include "editor/sprite_model_table.h"
#include "formats/game_data.h"

namespace skynet::editor {

EditorAssetHost::EditorAssetHost(EditorViewers& viewers,
                                 formats::GameData& data,
                                 retroeng::render::Renderer& renderer,
                                 std::string mods_dir)
    : materials_(data.game()),
      game_assets_(data, &renderer, std::move(mods_dir)),
      robot_assets_(data::GameTables::ais(), viewers.model_viewer()) {
    game_assets_.materials = &materials_;
    game_assets_.viewer = viewers.model_viewer();
    game_assets_.sprite_view = viewers.sprite_viewer();
    game_assets_.sound_view = viewers.sound_viewer();
    game_assets_.music_view = viewers.music_viewer();
}

std::vector<retroeng::editor::AssetSource*> EditorAssetHost::sources() {
    return {&game_assets_, &robot_assets_};
}

void EditorAssetHost::forget() {
    game_assets_.forget();
}

std::vector<std::string> EditorAssetHost::model_files() {
    return game_assets_.model_files();
}

std::unique_ptr<TableSource> EditorAssetHost::sprite_model_table() {
    return std::make_unique<SpriteModelSource>();
}

std::unique_ptr<TableSource> EditorAssetHost::robot_table(
    const std::vector<std::string>& models,
    const std::vector<std::string>& sounds) {
    return std::make_unique<RobotTableSource>(models, sounds);
}

std::optional<std::vector<std::string>> EditorAssetHost::map_keys(
    const formats::MapFile& map) {
    return game_assets_.map_keys(map);
}

void EditorAssetHost::set_material_history(
    retroeng::editor::UndoStack& history) {
    materials_.editor_history = &history;
}

void EditorAssetHost::set_material_folder(
    const std::optional<std::string>& folder) {
    materials_.mod_folder = folder;
}

void EditorAssetHost::set_material_changed(std::function<void()> changed) {
    materials_.changed = std::move(changed);
}

void EditorAssetHost::register_commands(
    retroeng::commands::CommandRegistry& registry) {
    materials_.add_commands(registry);
}

}  // namespace skynet::editor
