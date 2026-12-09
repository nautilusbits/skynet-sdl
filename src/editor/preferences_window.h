#pragma once

// Settings > Preferences: the camera, the folders, the UI scale, the game's
// ENHANCED OPTIONS, the MCP server's port.

#include <functional>

namespace skynet::editor {

class EditorPrefs;
class EditorWindow;
class MissionOpener;
class PrefsFile;
class ShownLevel;
struct ViewChoices;

class PreferencesWindow {
public:
    PreferencesWindow(EditorWindow& window, EditorPrefs& prefs,
                      PrefsFile& prefs_file, ViewChoices& view,
                      ShownLevel& shown, MissionOpener& opener);

    void draw(const std::function<void(EditorPrefs&)>& mcp_rows);

    void open() { show_settings_ = true; }

private:
    EditorWindow& window_;
    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    ViewChoices& view_;
    ShownLevel& shown_;
    MissionOpener& opener_;
    bool show_settings_ = false;
};

}  // namespace skynet::editor
