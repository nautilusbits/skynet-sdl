#pragma once

// The Play menu and its keys: Preview, Play-test in game window, and Fire
// trigger (the selected record's chain fired once on a headless copy, what
// happened written to the log, then set off in a preview from the camera).

namespace skynet::editor {

class EditorSession;
class InspectModel;
class PlayTestRunner;
class PreviewPlayer;
class Selection;
class ShownLevel;

class PlayMenu {
public:
    PlayMenu(EditorSession& session, ShownLevel& shown, Selection& selection,
             PreviewPlayer& preview, PlayTestRunner& play_test,
             InspectModel& inspect);

    /// The Play menu (Preview, Preview from camera, Inspect, Play-test, Fire
    /// trigger).
    void draw();
    /// F5 / Shift+F5 / Ctrl+F5 / Ctrl+Shift+F5 / F6 / F8 with the editor's
    /// keys.
    void keys();

private:
    /// Play > Fire trigger: the selected record's chain fired once on a
    /// headless copy, what happened written to the log; then a preview from
    /// the camera sets it off in the running game. False: nothing to fire.
    bool fire_selected();
    /// Play > Inspect: the Inspect window up or down.
    void flip_inspect();

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    PreviewPlayer& preview_;
    PlayTestRunner& play_test_;
    InspectModel& inspect_;
};

}  // namespace skynet::editor
