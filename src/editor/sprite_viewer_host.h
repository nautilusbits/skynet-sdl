#pragma once

// The editor's side of the sprite viewer (Port of
// SkyNet.Edit/EditorApp.Sprites.cs): sprite.model and sprite.uses.

#include <optional>
#include <string>
#include <vector>

#include "data/table_rows.h"
#include "editor/editor_world.h"
#include "editor/sprite_viewer.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class AssetActions;
class EditorSession;
class EditorTables;
class EditorWindow;
class MissionOpener;
class ModMounts;
class SaveSlot;
class Selection;

class SpriteViewerHost : public SpriteHost {
public:
    SpriteViewerHost(EditorSession& session, Selection& selection,
                     SaveSlot& save_slot, ModMounts& mods,
                     MissionOpener& opener, EditorWindow& window,
                     EditorTables& tables, AssetActions& assets,
                     retroeng::commands::CommandRegistry& commands);

    /// sprite.*.
    void register_commands();

    // SpriteHost
    std::optional<std::vector<OutlinerItem>> uses(int sprite) override;
    void jump_to(const OutlinerItem& item) override;
    std::optional<data::SpriteModelRow> mapped(const std::string& key) override;
    std::optional<std::string> save_mod() override;
    void replace_sprite(const std::string& key) override;
    void edit_row(const std::string& key) override;

private:
    /// sprite.model: the .glb into the save mod, its sprite_models row set (one
    /// undo step), the row shown.
    std::string sprite_model(const std::string& sprite, const std::string& glb);
    /// sprite.uses: the pickup item, then each entity as "instance @offset".
    std::string sprite_uses(const std::string& sprite);

    EditorSession& session_;
    Selection& selection_;
    SaveSlot& save_slot_;
    ModMounts& mods_;
    MissionOpener& opener_;
    EditorWindow& window_;
    EditorTables& tables_;
    AssetActions& assets_;
    retroeng::commands::CommandRegistry& commands_;
};

}  // namespace skynet::editor
