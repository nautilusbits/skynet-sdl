#pragma once

// The small interface the Assets panel (EditorAssets) needs from the game-asset
// slice (the C# GameAssets.cs and RobotAssets.cs, and MaterialEdits.cs): a data
// set's host is EditorAssetHost. The viewers are the editor's own
// (EditorViewers), not the host's.
//
// The panel itself (retroeng::editor::AssetsPanel / AssetBrowser /
// AssetCommands) is the engine's.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/editor/asset_browser.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/table_sources.h"

namespace skynet::formats {
class MapFile;
}

namespace skynet::editor {

/// A data set's game assets as the editor uses them: the browser's sources,
/// the model list of the tables, the shown map's scope keys, the material
/// edits and the asset slice's commands. The model, sprite, sound and music
/// viewers are the editor's own (EditorViewers) and are not part
/// of the host.
class AssetsHost {
public:
    virtual ~AssetsHost() = default;

    /// Each of the game's kinds as an AssetSource (GameAssets, RobotAssets).
    virtual std::vector<retroeng::editor::AssetSource*> sources() = 0;

    /// Forgets the previews and thumbnails made (C# GameAssets.Forget).
    virtual void forget() = 0;

    /// The .3D files of the model archives ("LASER1.3D"), for the tables'
    /// model combos (C# GameAssets.ModelFiles).
    virtual std::vector<std::string> model_files() = 0;

    /// The robot types' table (C# RobotTableSource) over `models` and
    /// `sounds`; null when this slice does not have it (the table is then
    /// left out).
    virtual std::unique_ptr<TableSource> robot_table(
        const std::vector<std::string>& models,
        const std::vector<std::string>& sounds) {
        (void)models;
        (void)sounds;
        return nullptr;
    }

    /// The sprite models' table (C# SpriteModelSource); null when absent.
    virtual std::unique_ptr<TableSource> sprite_model_table() {
        return nullptr;
    }

    /// The asset keys the map uses, the browser's scope (C# GameAssets.MapKeys);
    /// nullopt when the host cannot say.
    virtual std::optional<std::vector<std::string>> map_keys(
        const formats::MapFile& map) = 0;

    /// The material edits act on `history` and write into `folder` (nullopt:
    /// none chosen).
    virtual void set_material_history(
        retroeng::editor::UndoStack& history) = 0;
    virtual void set_material_folder(
        const std::optional<std::string>& folder) = 0;
    /// Raised after a material was written (the mod mounted again and the
    /// level's textures given their materials again).
    virtual void set_material_changed(std::function<void()> changed) = 0;

    /// The slice's own commands into the editor's registry: the material
    /// edits' material.get/material.set (MaterialEdits::add_commands). The
    /// viewers' commands (model.*, robot.*, sprite.*, sound.*, music.*) are
    /// registered by the editor's own viewer hooks.
    virtual void register_commands(
        retroeng::commands::CommandRegistry& registry) = 0;

    /// Before the panel draws: what the last frame let go freed (thumbnails).
    virtual void begin_frame() {}
};

}  // namespace skynet::editor
