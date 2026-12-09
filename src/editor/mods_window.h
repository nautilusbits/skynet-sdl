#pragma once

// File > Mods: the mods of the folder, which are on and their load order.

#include <string>
#include <vector>

#include "retroeng/core/mod_catalog.h"

namespace skynet::editor {

class EditorPrefs;
class EditorSession;
class PrefsFile;
class SaveSlot;
class UnsavedPrompt;
struct EditorOptions;

class ModsWindow {
public:
    ModsWindow(const EditorOptions& options, EditorSession& session,
               EditorPrefs& prefs, PrefsFile& prefs_file, SaveSlot& save_slot,
               UnsavedPrompt& prompt);

    void open();
    void draw();

private:
    const EditorOptions& options_;
    EditorSession& session_;
    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    SaveSlot& save_slot_;
    UnsavedPrompt& prompt_;
    bool show_mods_ = false;
    std::vector<retroeng::ModEntry> catalog_;
    std::vector<std::string> mod_edit_;
};

}  // namespace skynet::editor
