#pragma once

// The mods mounted for the game and the editor, and the whole-robot
// replacements not saved yet, an overlay on the save mod.

#include <string>
#include <vector>

#include "editor/robot_model_edits.h"

namespace skynet::editor {

class EditorPrefs;
class PrefsFile;
class SaveSlot;
struct EditorOptions;

class ModMounts {
public:
    ModMounts(const EditorOptions& options, EditorPrefs& prefs,
              PrefsFile& prefs_file, const SaveSlot& save_slot);

    /// The mod just written mounted on top, so the browser shows its assets.
    void mount_on_top(const std::string& name);
    /// The save mod mounted on top (none: nothing).
    void mount_save_mod();

    /// The whole-robot replacements not saved yet.
    RobotModelEdits& robot_models() { return robot_models_; }
    /// The unsaved robot edits written with File > Save into `folder` (the
    /// save mod's).
    std::vector<std::string> save_robot_models(const std::string& folder);

private:
    /// The mods `enabled` mounted for the game, the unsaved robot edits over
    /// the save mod.
    void mount(const std::vector<std::string>& enabled);

    const EditorOptions& options_;
    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    const SaveSlot& save_slot_;
    RobotModelEdits robot_models_;
};

}  // namespace skynet::editor
