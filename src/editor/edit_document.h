#pragma once

// Port of SkyNet.Edit/EditDocument.cs: the edited mission's map layers, each a
// MapLayer of edits over its raw DOS map, changed only through reversible
// commands (set fields, add, delete, edit link) on one UndoStack.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "editor/graph_layouts.h"
#include "formats/bsa.h"
#include "editor/outliner_states.h"
#include "formats/map_file.h"
#include "assets/missions/mission_file.h"
#include "assets/mods/map_layer.h"

namespace retroeng {
class VirtualFileSystem;
struct WorldInstance;
}  // namespace retroeng

namespace skynet::formats {
class GameData;
}

namespace skynet::editor {


/// The edited mission's map layers and its mission file, on one undo history.
/// A command keeps the layer before and after it, so undo and redo give back
/// the very same layer; a set merges into the entity's previous edit when that
/// applies identically, so a layer does not grow with every drag.
class EditDocument {
public:
    EditDocument();
    EditDocument(const EditDocument&) = delete;
    EditDocument& operator=(const EditDocument&) = delete;

    /// The trigger graphs' node positions (editor-only files, saved with the
    /// layers).
    GraphLayouts& layouts() { return layouts_; }
    /// The outliner's hidden and locked entities (editor-only files, saved with
    /// the layers).
    OutlinerStates& outliner() { return outliner_; }

    /// The undo and redo history; its save point is the document's.
    retroeng::editor::UndoStack& history() { return history_; }
    const retroeng::editor::UndoStack& history() const { return history_; }

    /// Raised with the layer's name whenever a command (or its undo) changes
    /// it.
    std::function<void(const std::string&)> layer_changed;

    /// Raised whenever a mission command (or its undo) changes mission().
    std::function<void()> mission_changed;

    /// True when the layers or the mission differ from what was last saved (or
    /// loaded).
    bool is_dirty() const { return history_.is_dirty(); }

    /// The mission file as it is now (instances, groups, start, exits, game
    /// properties); null: none.
    const std::shared_ptr<const missions::MissionFile>& mission() const {
        return mission_;
    }

    /// Where save() writes the mission in the mod (missions/MNN.json); null:
    /// the mission is not saved (a deathmatch arena's world is made up by the
    /// editor).
    void set_mission_path(std::optional<std::string> path) {
        mission_path_ = std::move(path);
    }
    const std::optional<std::string>& mission_path() const {
        return mission_path_;
    }

    /// True when the mission differs from what was loaded or last saved.
    bool mission_changed_since_save() const {
        return mission_ != saved_mission_;
    }

    /// The layer names, in the order they were added.
    const std::vector<std::string>& layers() const { return order_; }

    /// Adds `layer` over MAP.`number` (raw, as parsed) with its existing edits
    /// (none: an empty layer). mods::MapLayerException when they do not fit
    /// the map.
    void add_layer(std::string layer, int number, formats::MapFile base_map,
                   std::optional<mods::MapLayer> edits = std::nullopt);

    /// A mission's layers: every instance's layer over its raw DOS map, with
    /// the mods' layer file when `vfs` has one (one that does not read or fit
    /// starts empty, logged).
    static std::unique_ptr<EditDocument> load(
        formats::GameData& data,
        std::shared_ptr<const missions::MissionFile> mission,
        retroeng::VirtualFileSystem* vfs);

    /// Adds the layer of `instance` (one added to the mission) when the
    /// document does not have it yet: its raw DOS map with the mods' layer
    /// file. False when its map does not load.
    bool ensure_layer(formats::GameData& data,
                      const retroeng::WorldInstance& instance,
                      retroeng::VirtualFileSystem* vfs);

    /// Makes `after` (a MissionEdits result) the mission, one undo step.
    void set_mission(std::shared_ptr<const missions::MissionFile> after,
                     const std::string& label);

    /// The layer's edits as they are now.
    const mods::MapLayer& layer(const std::string& layer) const;

    /// The layer's raw DOS map, without its edits.
    const formats::MapFile& base_map(const std::string& layer) const;

    /// The layer's map number.
    int map_number(const std::string& layer) const;

    /// The map the layer plays: its edits applied to the raw map (built once
    /// per change).
    const formats::MapFile& map(const std::string& layer);

    /// Sets one field of entity `key`; consecutive sets of the same field
    /// merge into one step until end_drag().
    void set_field(const std::string& layer, int key, const std::string& field,
                   int value);

    /// Sets fields (JSON names, MapLayer::field_names()) and optionally the
    /// name of entity `key`. mods::MapLayerException when the key or a value
    /// does not fit.
    void set_fields(const std::string& layer, int key,
                    const std::map<std::string, int>& fields,
                    std::optional<std::string> name = std::nullopt,
                    std::optional<std::string> label = std::nullopt);

    /// Changes entity `key`'s link record (null: field unchanged): its act,
    /// next link, destroy type and parameter.
    void edit_link(const std::string& layer, int key,
                   std::optional<int> act = std::nullopt,
                   std::optional<int> next = std::nullopt,
                   std::optional<int> destroy_type = std::nullopt,
                   std::optional<int> destroy_param = std::nullopt);

    /// Adds an entity (its fields need a variant or flags) under the next free
    /// key at or above MapFile::first_added_key, the key it returns.
    int add_entity(const std::string& layer,
                   const std::map<std::string, int>& fields,
                   std::optional<std::string> name = std::nullopt);

    /// Deletes entity `key`: an added one loses its add, a base one gets a
    /// delete in place of its sets.
    void delete_entity(const std::string& layer, int key);

    /// Runs `body`'s layer commands as one undo step `label`; when it throws,
    /// every layer it changed goes back and nothing is recorded. `also`: an
    /// edit of another store already done, undone and redone with the step.
    /// `merge`: the step's merge key, read once the body ran.
    void group(const std::string& label, const std::function<void()>& body,
               std::unique_ptr<retroeng::editor::UndoCommand> also = nullptr,
               std::function<std::string()> merge = {});

    /// As group(), the other store's edit done by `body` last and returned.
    void group_with(
        const std::string& label,
        const std::function<std::unique_ptr<retroeng::editor::UndoCommand>()>&
            body);

    /// Ends a drag: the next set is a step of its own.
    void end_drag();

    bool undo();
    bool redo();

    /// The layers were written as they are now.
    void mark_saved();

    /// The layers whose edits differ from what was loaded or last saved.
    std::vector<std::string> changed_layers() const;

    /// Writes the layers to the folder mod `mod_folder`
    /// (maps/<layer>.layer.json, and a mod.json named after the folder when it
    /// has none) and marks them saved: the changed layers, or with `all` every
    /// changed or non-empty one; and the mission file when it changed, or with
    /// `all` when it was edited since it was loaded. The paths written,
    /// relative to the mod.
    std::vector<std::string> save(const std::string& mod_folder,
                                  bool all = false);

    /// The play-test's copy: every layer the document holds, an empty one too,
    /// and the mission file when it was edited, written to `mod_folder`; the
    /// document stays unsaved. The paths written.
    std::vector<std::string> write_copy(const std::string& mod_folder);

    /// The layers and mission a write_copy() left in `folder` (an autosave)
    /// made the document's, one undo step with `also` (other stores' steps
    /// already applied: the terrains'); the document stays unsaved. The
    /// layers restored; mods::MapLayerException or WorldFormatException when a
    /// file does not read or fit (nothing changes then, `also` undone).
    std::vector<std::string> restore(
        const std::string& folder,
        std::vector<std::unique_ptr<retroeng::editor::UndoCommand>> also = {});

    /// What restore(`folder`) would change: the layers whose file differs
    /// from the layer now, and whether the mission does.
    struct RestoreChanges {
        int layers = 0;
        bool mission = false;
    };
    RestoreChanges changes_in(const std::string& folder) const;

    /// The most a restored file may hold: a bigger one is no autosave.
    static constexpr std::uintmax_t restore_max_bytes = std::uintmax_t{64}
                                                        << 20;
    /// A restored file's bytes; std::runtime_error past restore_max_bytes.
    static std::vector<std::uint8_t> read_restored(
        const std::filesystem::path& path);

    /// Every field of an entity as one line of text (byte blocks in hex): two
    /// entities with the same text are the same entity.
    static std::string entity_text(const formats::MapEntity& entity);

private:
    friend class EditMissionCommand;
    friend class EditGroupCommand;
    friend class EditLayerCommand;

    using LayerPtr = std::shared_ptr<const mods::MapLayer>;

    struct Entry {
        Entry(int number_, formats::MapFile base_, LayerPtr layer_)
            : number(number_),
              base(std::move(base_)),
              layer(std::move(layer_)),
              saved(layer) {}

        int number = 0;
        formats::MapFile base;
        LayerPtr layer;
        LayerPtr saved;
        std::optional<formats::MapFile> map;

        bool changed() const { return layer != saved; }
    };

    void load_layer(formats::BsaArchive& archive,
                    const retroeng::WorldInstance& instance,
                    retroeng::VirtualFileSystem* vfs);
    Entry& get(const std::string& layer);
    const Entry& get(const std::string& layer) const;
    void put(const std::string& layer, LayerPtr value);
    formats::MapFile check(const std::string& layer,
                           const mods::MapLayer& edits);
    /// The layer with a set on `key`: folded into the entity's last edit when
    /// that gives the same entity and names as a separate set, else a set of
    /// its own.
    LayerPtr with_set(const std::string& layer, const mods::MapLayer& before,
                      int key, const std::map<std::string, int>& fields,
                      const std::optional<std::string>& name);
    void run(const std::string& layer, const std::string& label,
             LayerPtr before, LayerPtr after, std::optional<std::string> merge);
    void put_mission(std::shared_ptr<const missions::MissionFile> value);
    void grouped(
        const std::string& label,
        const std::function<std::unique_ptr<retroeng::editor::UndoCommand>()>&
            body,
        std::unique_ptr<retroeng::editor::UndoCommand> also,
        std::function<std::string()> merge);

    static std::map<std::string, int> fields(
        const std::map<std::string, int>& input);
    /// The mod's maps folder, and its mod.json when it has none (then in
    /// `written`).
    static void begin(const std::string& mod_folder,
                      std::vector<std::string>& written);
    static void write_file(const std::string& path,
                           const std::vector<std::uint8_t>& bytes);
    static void write_file(const std::string& path, std::string_view text);

    retroeng::editor::UndoStack history_;
    GraphLayouts layouts_;
    OutlinerStates outliner_;

    std::map<std::string, Entry> layers_;
    std::vector<std::string> order_;
    std::map<std::string, LayerPtr>* group_ = nullptr;

    std::shared_ptr<const missions::MissionFile> mission_;
    std::shared_ptr<const missions::MissionFile> saved_mission_;
    std::shared_ptr<const missions::MissionFile> loaded_mission_;
    std::optional<std::string> mission_path_;
};

}  // namespace skynet::editor
