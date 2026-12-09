#pragma once

// The editor's AssetsHost over the game-asset slice: the game's own assets
// (GameAssets), the robots (RobotAssets), the sprite models' table
// (SpriteModelSource) and the material edits, over the editor's viewers. The C#
// EditorApp.Assets.cs joins these the same way (AssetsFor).

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/assets_host.h"
#include "editor/game_assets.h"
#include "editor/material_edits.h"
#include "editor/robot_assets.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
class MapFile;
}  // namespace skynet::formats

namespace skynet::editor {

class EditorViewers;

class EditorAssetHost final : public AssetsHost {
public:
    EditorAssetHost(EditorViewers& viewers, formats::GameData& data,
                    retroeng::render::Renderer& renderer, std::string mods_dir);

    std::vector<retroeng::editor::AssetSource*> sources() override;

    void forget() override;
    std::vector<std::string> model_files() override;

    std::unique_ptr<TableSource> sprite_model_table() override;

    std::unique_ptr<TableSource> robot_table(
        const std::vector<std::string>& models,
        const std::vector<std::string>& sounds) override;

    std::optional<std::vector<std::string>> map_keys(
        const formats::MapFile& map) override;

    void set_material_history(retroeng::editor::UndoStack& history) override;
    void set_material_folder(const std::optional<std::string>& folder) override;
    void set_material_changed(std::function<void()> changed) override;

    void register_commands(
        retroeng::commands::CommandRegistry& registry) override;
    void begin_frame() override { game_assets_.free_retired(); }

private:
    MaterialEdits materials_;
    GameAssets game_assets_;
    RobotAssets robot_assets_;
};

}  // namespace skynet::editor
