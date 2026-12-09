#pragma once

// The editor's keys: Ctrl+O/S/Z/Y, F1, F11, Home, then the place, clipboard,
// play and terrain ones.

namespace skynet::editor {

class EditorCamera;
class EditorSession;
class EditorWindow;
class HelpWindow;
class MissionBrowser;
class MissionSave;
class PlacePanel;
class PlayMenu;
class SelectionEdits;
class TerrainTools;
class Viewport;

/// What the shortcuts act on.
struct ShortcutParts {
    EditorSession& session;
    EditorCamera& camera;
    EditorWindow& window;
    Viewport& viewport;
    MissionSave& save;
    MissionBrowser& missions;
    HelpWindow& help_window;
    PlacePanel& place;
    SelectionEdits& edits;
    PlayMenu& play_menu;
    TerrainTools& terrain_tools;
};

class Shortcuts {
public:
    explicit Shortcuts(const ShortcutParts& parts);

    /// Ctrl+O/S/Z/Y, F1, F11, Home.
    void poll();

private:
    const ShortcutParts parts_;
};

}  // namespace skynet::editor
