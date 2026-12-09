#pragma once

// File > Save (Port of SkyNet.Edit/EditorApp.Save.cs): the edited layers, the
// terrains, the robot models and the tables into a folder mod, mounted again.

#include <functional>
#include <string>

namespace skynet::editor {

class EditorSession;
class EditorTables;
class LevelTerrain;
class ModMounts;
class SaveSlot;

class MissionSave {
public:
    MissionSave(EditorSession& session, SaveSlot& save_slot,
                EditorTables& tables, LevelTerrain& terrain, ModMounts& mods);

    /// Writes the document (and the preferences); false with a reason logged.
    bool save();
    /// A table holds an edit not saved.
    bool unsaved_tables() const;
    /// Writes the edited layers (and mission) to the folder mod `name`.
    bool save_to(const std::string& name, bool all);

    /// A save without a mod asks for its name.
    std::function<void()> ask_name;
    /// The document was written to its mod (its autosaves are spent).
    std::function<void()> saved;

private:
    /// File > Save with no mission open: the unsaved robot models alone.
    bool robots_only();

    EditorSession& session_;
    SaveSlot& save_slot_;
    EditorTables& tables_;
    LevelTerrain& terrain_;
    ModMounts& mods_;
};

}  // namespace skynet::editor
