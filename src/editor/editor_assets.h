#pragma once

// The Assets panel (Port of SkyNet.Edit/EditorApp.Assets.cs): the engine's
// panel over the game's assets, scoped to the shown map, "Override in mod"
// writing into the folder a Save goes to; its actions the editor's asset
// commands (asset.list, asset.open, asset.override, ...), which --command runs
// too; the Model Viewer under the panel; the material edits' folder and mount.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/asset_actions.h"

namespace retroeng {
struct Vec2;
}
namespace retroeng::commands {
class CommandRegistry;
}
namespace retroeng::editor {
class AssetBrowser;
class AssetCommands;
class AssetsPanel;
struct AssetEntry;
}  // namespace retroeng::editor
namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class AssetsHost;
class EditorLayout;
class EditorPrefs;
class EditorSession;
class EditorTables;
class EditorViewers;
class EditorWindow;
class ModMounts;
class PrefsFile;
class SaveSlot;
class ShownLevel;
class TableGrid;
class TablesWindow;
struct EditorOptions;

class EditorAssets : public AssetActions {
public:
    EditorAssets(const EditorOptions& options, EditorSession& session,
                 ShownLevel& shown, EditorWindow& window, EditorLayout& layout,
                 EditorPrefs& prefs, PrefsFile& prefs_file, SaveSlot& save_slot,
                 ModMounts& mods, EditorViewers& viewers, EditorTables& tables,
                 retroeng::commands::CommandRegistry& commands);
    ~EditorAssets() override;

    EditorAssets(const EditorAssets&) = delete;
    EditorAssets& operator=(const EditorAssets&) = delete;

    /// The Assets panel and the Model Viewer under it (C# AssetsPanelFrame);
    /// `log_top` where the Log window starts.
    void frame(const retroeng::Vec2& at, const retroeng::Vec2& size,
               float log_top);
    /// The Assets panel over `data`'s assets, made again when the data set
    /// changed.
    AssetsHost* for_data(formats::GameData& data);
    /// The Tables window's robots grid; null: none.
    TableGrid* robot_grid();

    /// for_data of the data set shown.
    AssetsHost* ready();
    /// The Tables window, made when it is not yet; null: none.
    TablesWindow* tables_window();
    /// Null until for_data() made it.
    AssetsHost* host() const { return assets_host_.get(); }

    /// The View menu's tick: kept in the preferences, or for this run only (a
    /// command showed it).
    bool visible() const;
    void set_visible(bool visible);

    // AssetActions
    void run_command(const std::string& line) override;
    void refresh() override;
    void open_model(const std::string& name) override;

private:
    /// The shown map's assets as the browser's scope.
    void scope_to_level(retroeng::editor::AssetBrowser& browser);
    /// A model or robot selected: its viewer opened at once.
    void open_on_select(retroeng::editor::AssetBrowser& browser);
    /// The Model Viewer window under the Assets panel, down to the Log.
    void model_viewer_frame(float log_top);
    /// model.gltf: the files GltfExport writes, said in the command's output.
    static std::string model_gltf(formats::GameData& data,
                                  const std::string& which,
                                  const std::string& dir);
    /// Material edits go to the save mod's folder (earlier steps keep the
    /// folder they wrote).
    void materials_to(const std::optional<std::string>& folder);
    /// A material written: the save mod mounted again and the shown level's
    /// textures given their materials again.
    void materials_changed();
    /// An asset copied into the save mod: the mod mounted again, the browser
    /// refreshed.
    void asset_overridden(const retroeng::editor::AssetEntry& entry,
                          const std::vector<std::string>& written);
    /// The Assets panel's filters from the preferences.
    void from_prefs();

    const EditorOptions& options_;
    EditorSession& session_;
    ShownLevel& shown_;
    EditorWindow& window_;
    EditorLayout& layout_;
    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    SaveSlot& save_slot_;
    ModMounts& mods_;
    EditorViewers& viewers_;
    EditorTables& tables_;
    retroeng::commands::CommandRegistry& commands_;
    std::unique_ptr<AssetsHost> assets_host_;
    /// The browser, its commands and the panel over them.
    std::unique_ptr<retroeng::editor::AssetBrowser> asset_browser_;
    std::unique_ptr<retroeng::editor::AssetCommands> asset_commands_;
    std::unique_ptr<retroeng::editor::AssetsPanel> assets_panel_;
    /// The entry selected last frame: selecting a model opens its viewer.
    std::string selected_asset_key_;
    /// The data set the panel was made for.
    formats::GameData* assets_data_ = nullptr;
    /// The shown level's scope the browser was given.
    std::optional<std::string> assets_scope_;
    /// The panel up for this run only (a command showed it).
    bool assets_shown_ = false;
    bool command_ran_ = false;
    /// The folder last given the material edits.
    bool materials_folder_set_ = false;
    std::optional<std::string> materials_folder_;
};

}  // namespace skynet::editor
