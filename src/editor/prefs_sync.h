#pragma once

// The editor's state and the preferences in step: what a run changes is kept,
// and preferences put in place (Reset settings, the pref command) are applied
// to the view. "pref" lists the preferences, prints one, or sets one as the
// file names it ("pref showRobots false"); "pref.reset" is View > Reset
// settings; "view_distance" sets how far the viewport draws (Port of
// SkyNet.Edit/EditorApp.Prefs.cs).

#include <optional>
#include <string>

#include "editor/editor_prefs.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class EditorWindow;
class LinkLines;
class MarkerBoxes;
class MissionOpener;
class PlacePanel;
class PrefsFile;
class SaveSlot;
class ShownLevel;
class TransformTool;
struct ViewChoices;

class PrefsSync {
public:
    PrefsSync(EditorPrefs& prefs, PrefsFile& prefs_file, ViewChoices& view,
              SaveSlot& save_slot, ShownLevel& shown, MissionOpener& opener,
              EditorWindow& window, TransformTool& transform, PlacePanel& place,
              MarkerBoxes& markers, LinkLines& links);

    /// The fields the preferences stand for set from them (start, reset, the
    /// pref command).
    void view_from_prefs();
    /// The editor's state into the preferences; a change marks them for
    /// writing.
    void capture();
    /// View > Reset settings: the preferences back to their defaults.
    void reset_settings();
    /// "pref" (lists, prints or sets one), "pref.reset" and "view_distance".
    void register_commands(retroeng::commands::CommandRegistry& commands);

private:
    /// Replaces the preferences (Reset settings, the pref command) and applies
    /// them to the view.
    void use_prefs(EditorPrefs next);
    std::string pref_command(const std::optional<std::string>& name,
                             const std::string& value);
    std::string view_distance_command(const std::optional<std::string>& units);

    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    ViewChoices& view_;
    SaveSlot& save_slot_;
    ShownLevel& shown_;
    MissionOpener& opener_;
    EditorWindow& window_;
    TransformTool& transform_;
    PlacePanel& place_;
    MarkerBoxes& markers_;
    LinkLines& links_;
};

}  // namespace skynet::editor
