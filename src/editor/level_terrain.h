#pragma once

// The terrains of the open document's maps: the edited height fields (their
// steps on the document's history), the shown level's view of its own, and the
// ground picks and drops stand on, kept in step with the edits.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace retroeng::editor {
class UndoCommand;
}
namespace retroeng::physics {
class HeightField;
}
namespace skynet {
class Level;
class Terrain;
}  // namespace skynet

namespace skynet::editor {

class EditDocument;
class EditorSession;
class EditorWindow;
class LiveGround;
class ShownLevel;
class TerrainEdit;
class TerrainModeModel;
class TerrainModeView;
class TerrainModel;

/// Whether a terrain view may make the model of a level that has none yet.
enum class TerrainModelUse { Existing, Create };

class LevelTerrain {
public:
    LevelTerrain(EditorSession& session, ShownLevel& shown,
                 EditorWindow& window);
    ~LevelTerrain();

    LevelTerrain(const LevelTerrain&) = delete;
    LevelTerrain& operator=(const LevelTerrain&) = delete;

    /// The shown level's terrain view: made for a new level (its model kept per
    /// map number while the document is open); null indoors or without a model.
    TerrainModeView* view(TerrainModelUse use);
    void level_changed();
    /// Picking, floor snap and drops stand on the edited ground: each change
    /// rewrites its corners of the collision field, dab by dab.
    void refresh_ground(TerrainModeView* view);
    /// The shown level's ground for picks and collision, the edits in; made on
    /// first need (an edited model's field, else the level's WLD), then kept in
    /// step by refresh_ground().
    retroeng::physics::HeightField* ground_field();
    /// The map's edited WLD (the Terrain mode's); null when it is unedited.
    std::optional<std::vector<std::uint8_t>> edited_wld(int map);
    /// Save: every changed terrain into the mod folder; the paths written.
    std::vector<std::string> save(const std::string& folder);
    /// The edited terrains into the play-test mod.
    void write_copies(const std::string& folder);
    /// The terrains a write_copies() left in `folder` (an autosave) made the
    /// document maps', as steps applied but not recorded (the caller's undo
    /// step takes them). std::runtime_error when one does not read or fit
    /// (none applied then).
    std::vector<std::unique_ptr<retroeng::editor::UndoCommand>> restore(
        const std::string& folder, const std::string& label);
    /// How many terrains restore(`folder`) would change.
    int changes_in(const std::string& folder);

    /// The view's model is edited: a level built again draws its field.
    void mark_edited(const TerrainModel& model);
    /// The document is another one: its terrains go.
    void forget_document();

private:
    /// The terrain model of an outdoor map, its steps on the document's
    /// history (null: no WLD).
    std::unique_ptr<TerrainModeModel> new_model(int map, EditDocument& doc);
    /// The models are the open document's (another one's dropped).
    void follow_document();

    EditorSession& session_;
    ShownLevel& shown_;
    EditorWindow& window_;
    std::unique_ptr<TerrainModeView> terrain_view_;
    /// The models of the document's maps (by map number) and their terrains,
    /// and the models edited since it opened.
    std::map<int, std::unique_ptr<TerrainEdit>> terrain_edits_;
    std::map<int, std::unique_ptr<TerrainModeModel>> terrain_models_;
    std::unordered_set<const TerrainModel*> terrain_edited_;
    EditDocument* terrain_doc_ = nullptr;
    Level* live_ground_of_ = nullptr;
    std::unique_ptr<LiveGround> live_ground_;
    /// The view's own ground (the C++ Level keeps its own private).
    std::unique_ptr<Terrain> terrain_ground_;
};

}  // namespace skynet::editor
