#pragma once

// File > Save As Mod: the folder mod to save to, asked for.

#include <string>

namespace skynet::editor {

class EditorWindow;
class MissionSave;
class SaveSlot;

class SaveAsWindow {
public:
    SaveAsWindow(EditorWindow& window, SaveSlot& save_slot, MissionSave& save);

    /// File > Save As: the dialog, or the question when there is no folder mod.
    void ask();
    void draw();

private:
    EditorWindow& window_;
    SaveSlot& save_slot_;
    MissionSave& save_;
    bool show_save_as_ = false;
    std::string save_as_name_;
    std::string save_as_error_;
};

}  // namespace skynet::editor
