#pragma once

// The main menu bar (Port of SkyNet.Edit/EditorApp.Menus.cs): File, Edit, View,
// Play, Settings, Help, the gizmo's and the Terrain mode's boxes.

#include <string>

namespace skynet::editor {

class AboutWindow;
class Autosave;
class EditorPrefs;
class EditorSession;
class HelpWindow;
class MissionBrowser;
class MissionSave;
class ModsWindow;
class NewMapWindows;
class PlayMenu;
class PreferencesWindow;
class PrefsSync;
class SaveAsWindow;
class SaveSlot;
class Selection;
class SelectionEdits;
class Shortcuts;
class TerrainTools;
class TransformTool;
class UnsavedPrompt;
class ViewMenu;
struct EditorOptions;

/// What the main menu acts on.
struct MainMenuParts {
    const EditorOptions& options;
    EditorSession& session;
    Selection& selection;
    EditorPrefs& prefs;
    SaveSlot& save_slot;
    MissionSave& save;
    SaveAsWindow& save_as;
    UnsavedPrompt& prompt;
    MissionBrowser& missions;
    ModsWindow& mods_window;
    NewMapWindows& new_maps;
    PreferencesWindow& preferences;
    HelpWindow& help_window;
    AboutWindow& about;
    SelectionEdits& edits;
    PrefsSync& prefs_sync;
    TransformTool& transform;
    TerrainTools& terrain_tools;
    ViewMenu& view_menu;
    PlayMenu& play_menu;
    Shortcuts& shortcuts;
    Autosave& autosave;
};

class MainMenu {
public:
    explicit MainMenu(const MainMenuParts& parts);

    /// The main menu bar and the menus it drops; the height it takes.
    float draw();

private:
    /// One main-menu entry (`name`): the item the forced key points at is
    /// pressed while `force_menu_` names it.
    bool menu(const char* name);

    /// A menu key pressed (--menu): its name, opened on the next frame; and
    /// the step of the synthetic pointer move that picks its item.
    std::string force_menu_;
    int force_step_ = 0;
    const MainMenuParts parts_;
};

}  // namespace skynet::editor
