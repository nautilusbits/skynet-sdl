#pragma once

// What the editor has open: the data set (and the other game's beside it), its
// baked map blocks, the mission or arena as a world, and its document (the
// edited layers) with their change counts.

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "editor/edit_document.h"
#include "editor/editor_world.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/transfrm_prs.h"
#include "assets/missions/mission_file.h"

namespace skynet::baking {
class BlockStore;
}

namespace skynet::editor {

/// What a File > Open names: a mission, or a deathmatch arena (a NETLEVEL.PRS
/// map) of a data set.
struct OpenTarget {
    formats::GameKind game = formats::GameKind::SkyNet;
    int number = 1;
    bool arena = false;

    bool operator==(const OpenTarget& other) const {
        return game == other.game && number == other.number &&
               arena == other.arena;
    }
    bool operator!=(const OpenTarget& other) const { return !(*this == other); }
};

class EditorSession {
public:
    /// `data`: the app's, which it outlives. `blocks`: its baked map blocks
    /// (may be null: maps bake from the raw files).
    EditorSession(formats::GameData& data,
                  std::unique_ptr<baking::BlockStore> blocks);
    ~EditorSession();

    EditorSession(const EditorSession&) = delete;
    EditorSession& operator=(const EditorSession&) = delete;

    /// The data set's map blocks through the mods folder, baked where missing
    /// or stale (as the game does); null when the folder cannot be written.
    static std::unique_ptr<baking::BlockStore> open_blocks(
        const std::string& mods_dir, formats::GameData& data);

    // ---- the data set -------------------------------------------------------

    formats::GameData* data() const { return data_; }
    baking::BlockStore* blocks() const { return blocks_.get(); }

    /// `game`'s data (null when it is not there).
    formats::GameData* data_of(formats::GameKind game);

    /// The other data set is `game`'s.
    bool can_switch(formats::GameKind game) const;

    /// Makes the other data set the one shown (the open document gone before),
    /// its map blocks baked where stale.
    void switch_data(const std::string& mods_dir);

    const formats::TransfrmPrs& transfrm();

    // ---- what is open -------------------------------------------------------

    EditDocument* doc() const { return doc_.get(); }
    EditorWorld* world() const { return world_.get(); }
    bool arena_open() const { return arena_open_; }

    /// The mission or arena open, as it was asked for.
    const OpenTarget& current_open() const { return current_open_; }
    /// The mission or arena open.
    OpenTarget current() const;

    /// The document is dirty.
    bool is_dirty() const { return doc_ != nullptr && doc_->is_dirty(); }

    /// Mission `number`'s world as the game reads it.
    std::shared_ptr<missions::MissionFile> load_mission(int number);

    /// The mission's document; `opened` is called once it stands.
    void open(std::shared_ptr<missions::MissionFile> file);
    /// Deathmatch arena MAP.`map` as a one-instance world.
    std::shared_ptr<missions::MissionFile> open_arena(int map);
    /// The world and the document let go.
    void close();

    // ---- the document -------------------------------------------------------

    /// A document stands in the old one's place.
    std::function<void()> opened;
    /// A layer's edits changed.
    std::function<void(const std::string& layer)> layer_changed;
    /// An outliner toggle changed a layer.
    std::function<void(const std::string& layer)> outliner_changed;

    /// Edit > Undo's stack: the mission's, else the one for edits without a
    /// mission (the assets' and the tables').
    retroeng::editor::UndoStack& history();

    /// The document's layer of an instance (null: the document has none).
    std::optional<std::string> layer_of(
        const std::optional<std::string>& instance) const;
    /// How many times the layer changed since the document opened (0: none, or
    /// no such layer).
    int layer_version(const std::string& layer) const;

    /// The instance's entity, by MAP offset.
    const formats::MapEntity* entity_at(const std::string& instance, int key);

    /// The edited map of `instance` (null: none to bake from).
    std::optional<formats::MapFile> edited_map(
        const retroeng::WorldInstance& instance);

    /// The document's map for the shown instance when its layer has edits
    /// since it was opened (the level then bakes from it); null: the data's
    /// block as it is.
    const formats::MapFile* shown_edits(
        const retroeng::WorldInstance& instance);

    /// shown_edits without what the outliner hides.
    const formats::MapFile* view_edits(const retroeng::WorldInstance& instance);

    /// One mission command (a MissionEdits step), its new instances' layers
    /// added first; a result that is not a valid mission is logged, not
    /// applied.
    void edit_mission(const std::string& label,
                      const std::function<missions::MissionFile(
                          const missions::MissionFile&)>& edit);

private:
    /// The other data set beside `data` (Future Shock beside SkyNET's, SkyNET's
    /// beside Future Shock's); null when it is not there.
    static std::unique_ptr<formats::GameData> other_data(
        formats::GameData& data);

    std::unique_ptr<EditorWorld> make_world(
        std::shared_ptr<const missions::MissionFile> file);
    /// A document opened: its layers and callbacks.
    void document_opened();
    /// The document's mission changed (an instance added or removed): the
    /// world and the outliner follow.
    void mission_edited();

    formats::GameData* data_ = nullptr;
    std::unique_ptr<baking::BlockStore> blocks_;
    /// The other data set (SkyNET or Future Shock) when it is there; Open
    /// Mission switches, as the game's SwitchGame does.
    std::unique_ptr<formats::GameData> other_data_;
    /// The data set the editor switched to (data_ then points into it); null
    /// while data_ is the one the app opened.
    std::unique_ptr<formats::GameData> active_owned_;
    std::optional<formats::TransfrmPrs> transfrm_;

    /// The mission or arena open.
    OpenTarget current_open_;
    /// The deathmatch arena open (File > Open Arena); false: a mission.
    bool arena_open_ = false;

    std::unique_ptr<EditorWorld> world_;
    std::unique_ptr<EditDocument> doc_;
    /// Edit > Undo's stack while no mission is open (the assets' and tables'
    /// edits).
    retroeng::editor::UndoStack no_doc_history_;
    /// Each layer's change count, and what it was when the document opened: a
    /// layer changed since then bakes from the document.
    std::map<std::string, int> layer_versions_;
    std::map<std::string, int> opened_versions_;

    /// The shown map with the outliner's hidden entities left out.
    std::optional<formats::MapFile> view_edits_;
    std::string view_edits_layer_;
    int view_edits_version_ = -1;
    std::set<int> view_hidden_;
};

}  // namespace skynet::editor
