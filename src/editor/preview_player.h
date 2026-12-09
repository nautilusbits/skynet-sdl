#pragma once

// Play > Preview (editor plan step E9, Port of
// SkyNet.Edit/EditorApp.Preview.cs): the edited mission played in the editor's
// view by the game's PreviewSession and keys until Esc, then the edited level
// is built again.

#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>

#include "retroeng/core/math.h"
#include "retroeng/platform/input.h"
#include "assets/missions/mission_table.h"
#include "editor/level_entry.h"

namespace retroeng {
struct WorldInstance;
}
namespace skynet {
class Level;
class TextureStore;
}  // namespace skynet
namespace skynet::actors {
class EnemyRenderer;
}
namespace skynet::baking {
class MapBlock;
}
namespace skynet::weapons {
class WeaponRenderer;
}

namespace skynet::editor {

class CaptureClock;
class EditorCamera;
class EditorPrefs;
class EditorSession;
class EditorWindow;
class InspectModel;
class InspectWindow;
class LevelTerrain;
class MissionOpener;
class PreviewConsole;
class PreviewSession;
class ShownLevel;
class TransformTool;
class WindowReveal;
struct EditorOptions;
struct ViewChoices;

/// What Play > Fire trigger sets off once the preview plays: record `key` of
/// mission instance `instance`.
struct PreviewFire {
    std::string instance;
    int key = 0;
};

class PreviewPlayer {
public:
    PreviewPlayer(const EditorOptions& options, EditorSession& session,
                  ShownLevel& shown, EditorCamera& camera, ViewChoices& view,
                  const EditorPrefs& prefs, EditorWindow& window,
                  WindowReveal& reveal, CaptureClock& capture,
                  MissionOpener& opener, LevelTerrain& terrain,
                  TransformTool& transform, InspectModel& inspect,
                  InspectWindow& inspect_window);
    ~PreviewPlayer();

    PreviewPlayer(const PreviewPlayer&) = delete;
    PreviewPlayer& operator=(const PreviewPlayer&) = delete;

    /// Play > Preview: the shown instance played in the editor's view; at its
    /// player start, or where the camera is. False (logged) when it does not
    /// start. With `fire`, that record is set off once the preview has played
    /// a moment (Play > Fire trigger).
    bool start(bool from_camera,
               std::optional<PreviewFire> fire = std::nullopt);
    /// Ends the preview: the shown instance is built again as edited.
    void stop();
    /// One preview frame: the keys, the game's ticks, the level drawn. False:
    /// the preview ended, the editor draws the frame.
    bool frame(float dt, const std::optional<std::string>& screenshot);
    /// The preview's one line over the view, and the Inspect overlay.
    void overlay();
    /// A preview's baked block of an instance whose layer and terrain are
    /// unedited; null: built from the map.
    std::shared_ptr<const baking::MapBlock> block(
        const retroeng::WorldInstance& instance);

    /// A preview runs (the editor's panels and keys rest).
    bool running() const { return preview_ != nullptr; }
    /// The keys the window's events go to; null: no preview.
    retroeng::platform::Input* input() const { return play_input_.get(); }
    /// The game's action `name` held or let go (a script's); false: there is
    /// none.
    bool hold(const std::string& name, retroeng::platform::Input::State state);
    /// The preview's state logged (a script's checks): the soldier's yaw, god
    /// mode, the console.
    void report() const;

private:
    /// The session's map built for the view (the editor's level scope reused).
    void build_level();
    /// The record Play > Fire trigger asked for, set off once its time came.
    void fire_due();
    /// The session's view presented; `alpha` between the last two ticks.
    void draw(float alpha, const std::optional<std::string>& screenshot);

    const EditorOptions& options_;
    EditorSession& session_;
    ShownLevel& shown_;
    EditorCamera& camera_;
    ViewChoices& view_;
    const EditorPrefs& prefs_;
    EditorWindow& window_;
    WindowReveal& reveal_;
    CaptureClock& capture_;
    MissionOpener& opener_;
    LevelTerrain& terrain_;
    TransformTool& transform_;
    InspectModel& inspect_;
    InspectWindow& inspect_window_;
    /// The view and projection of the last frame drawn (the Inspect labels).
    retroeng::Mat4 view_projection_;
    /// The preview session (F5); null: the editor has its view.
    std::unique_ptr<PreviewSession> preview_;
    /// The mission the preview plays (null: the world is an arena's).
    std::optional<missions::Mission> preview_mission_;
    /// The game's console over the preview (` opens it); made at the first
    /// preview, its history kept for the next.
    std::unique_ptr<PreviewConsole> console_;
    /// The keys a preview reads (the preview's own bindings).
    std::unique_ptr<retroeng::platform::Input> play_input_;
    /// The preview's level, its textures and the two renderers that hold them.
    /// The order matters: the renderers go before the level and its textures.
    std::unique_ptr<Level> preview_level_;
    std::unique_ptr<TextureStore> preview_textures_;
    std::unique_ptr<actors::EnemyRenderer> preview_robots_;
    std::unique_ptr<weapons::WeaponRenderer> preview_weapons_;
    /// The instance and map the preview's level was built for.
    std::optional<std::pair<std::string, int>> preview_shown_;
    /// Where a stopped preview puts the editor back (the level it left).
    std::optional<std::string> return_to_;
    float preview_clock_ = 0.0f;
    /// The record to set off, the session clock it waits for and the map
    /// entry it was queued in (left or restarted: dropped).
    std::optional<PreviewFire> fire_;
    float fire_at_ = 0.0f;
    LevelEntry fire_entry_;
    /// F6 in the preview: until this ImGui time the line says how to fire.
    double fire_hint_until_ = 0.0;
    /// The pickups the preview's level hides (it reads a set, the session
    /// keeps one).
    std::unordered_set<int> preview_hidden_;
};

}  // namespace skynet::editor
