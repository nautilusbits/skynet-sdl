#pragma once

// Opens missions and arenas and shows their instances: the document, the level
// and the camera in step. The shown level is built again here when its layer's
// edits have paused.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/editor_session.h"
#include "formats/game_data.h"

namespace skynet::editor {

class EditorCamera;
class EditorWindow;
class PlaceKeeper;
class PrefsFile;
class SaveSlot;
class Selection;
class ShownLevel;
class WindowReveal;
struct OutlinerItem;

/// When the level shown changes: at once, or at the next frame's start (the
/// panels are built inside the present, after the frame's draws).
enum class LevelChanges { Now, NextFrame };

class MissionOpener {
public:
    MissionOpener(EditorSession& session, ShownLevel& shown,
                  EditorCamera& camera, Selection& selection,
                  PrefsFile& prefs_file, const SaveSlot& save_slot,
                  EditorWindow& window, WindowReveal& reveal,
                  PlaceKeeper& place);

    /// The data set is switched: what was made from the old one goes.
    std::function<void()> data_released;
    /// The old document is gone and no level is shown.
    std::function<void()> document_closed;
    /// A level stands in the view.
    std::function<void()> level_shown;

    /// Opens a mission (its start instance or `instance` shown).
    bool open(int number, std::optional<std::string> instance = std::nullopt);

    /// Deathmatch arena MAP.`map` as a one-instance world.
    bool open_arena(int map);

    /// Opens what `target` names, its data set first.
    void open_target(const OpenTarget& target);

    /// Makes `game`'s data the one shown: the level goes, its map blocks open
    /// (baked where stale). False (nothing changed) when that data is absent.
    bool use_game(formats::GameKind game);

    /// Opens an instance's level and puts the camera above its start.
    bool show(const std::string& instance, int arrival = 0,
              bool keep_camera = false);

    /// show() at the start of the next frame (from a panel: the frame being
    /// built still draws the level shown now).
    void show_next(const std::string& instance) { show_next_ = instance; }
    /// The instance asked for by show_next(), and what waited for the next
    /// frame (LevelChanges), shown.
    void show_asked();
    /// NextFrame while the panels are built: opens, shows and reloads asked
    /// then wait for show_asked().
    void set_changes(LevelChanges changes) { changes_ = changes; }
    /// NextFrame: `change` kept for show_asked() (true), else false (the
    /// caller changes the level now).
    bool later(std::function<void()> change);

    /// Builds the level again from the document (a look or view choice that
    /// the GPU resources follow).
    void reload();

    /// The camera to an entity (its instance shown first), a little back and
    /// above it.
    void fly_to(const OutlinerItem& item);

    /// Opens where the editor was when it closed (its camera too); mission 1
    /// when nothing is kept or it does not open.
    bool restore_place();

    /// The shown level baked again at `ns` (0: not due).
    void rebuild_at(std::int64_t ns) { rebuild_due_ = ns; }
    /// The shown level baked again from its edited layer once the edits have
    /// paused.
    void rebuild_when_due();

private:
    /// Loads the mission and its document, and shows the first instance.
    bool open_document(std::shared_ptr<missions::MissionFile> file,
                       std::optional<std::string> instance);

    EditorSession& session_;
    ShownLevel& shown_;
    EditorCamera& camera_;
    Selection& selection_;
    PrefsFile& prefs_file_;
    const SaveSlot& save_slot_;
    EditorWindow& window_;
    WindowReveal& reveal_;
    PlaceKeeper& place_;
    std::int64_t rebuild_due_ = 0;
    std::optional<std::string> show_next_;
    LevelChanges changes_ = LevelChanges::Now;
    std::vector<std::function<void()>> asked_;
};

}  // namespace skynet::editor
