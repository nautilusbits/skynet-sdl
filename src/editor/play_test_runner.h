#pragma once

// Play > Play-test in game window (Port of SkyNet.Edit/EditorApp.PlayTest.cs;
// Ctrl+F5, Ctrl+Shift+F5 from the camera): the game exe in a second window on
// the edited map; while it runs, the same key writes the edits again and the
// game reloads its map over the editor link, the soldier kept where he stands.

#include <memory>

namespace skynet::devtools {
class EditorLinkHost;
}

namespace skynet::editor {

class EditorCamera;
class EditorSession;
class GameProcess;
class LevelTerrain;
class SaveSlot;
class ShownLevel;
struct EditorOptions;

class PlayTestRunner {
public:
    PlayTestRunner(const EditorOptions& options, EditorSession& session,
                   ShownLevel& shown, EditorCamera& camera, SaveSlot& save_slot,
                   LevelTerrain& terrain);
    ~PlayTestRunner();

    PlayTestRunner(const PlayTestRunner&) = delete;
    PlayTestRunner& operator=(const PlayTestRunner&) = delete;

    /// A play-test's game window runs.
    bool running();
    /// Play > Play-test in game window: the edits written to the scratch mod,
    /// then the game started on the shown instance's map (or the running one
    /// asked to reload). False when nothing was started or sent.
    bool start(bool from_camera);
    /// Once a frame: the game's answers to the log.
    void frame();
    /// On exit: the game window closed, the link shut, the scratch mod gone.
    void end();

private:
    void stop_game();

    const EditorOptions& options_;
    EditorSession& session_;
    ShownLevel& shown_;
    EditorCamera& camera_;
    SaveSlot& save_slot_;
    LevelTerrain& terrain_;
    /// The play-test's game, its reload channel and the scratch mod's folder.
    std::unique_ptr<GameProcess> game_;
    std::unique_ptr<devtools::EditorLinkHost> link_;
};

}  // namespace skynet::editor
