#pragma once

// Port of SkyNet.Edit/MaterialEdits.cs: the Asset Viewer's "Material" combo
// (editor-tools plan, T1): a texture record's ENHANCED material written into
// the save mod's materials.json at once, each edit a step of history() (the
// editor's: Edit > Undo takes it back). The combo and the commands
// material.get and material.set do the same (a remote tool too).
//
//   combo / "material.set 230/014 metal" -> set -> materials.json ->
//   Materials::invalidate -> changed (the viewport)

#include <functional>
#include <optional>
#include <string>

#include "retroeng/editor/undo_stack.h"
#include "retroeng/render/surface.h"
#include "formats/game_data.h"
#include "assets/mods/material_table.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class MaterialEdits {
public:
    explicit MaterialEdits(formats::GameKind game) : game_(game) {}

    /// The word that removes the mod's own entry (the record then takes what is
    /// under it).
    static constexpr const char* inherit = "inherit";

    /// The undo stack the edits go on: the editor's, shared with the mission's
    /// edits (a step carries its file's path, so it undoes into the mod it
    /// wrote whichever is the save mod now).
    retroeng::editor::UndoStack history;

    /// The stack a set() goes on instead of history when set: the editor's
    /// own (AssetsHost::set_material_history), so the material edits share
    /// Edit > Undo with the mission's edits. UndoStack is not assignable, so
    /// the stack is pointed at rather than moved in.
    retroeng::editor::UndoStack* editor_history = nullptr;

    /// The mod folder edits go to; none: nothing is written.
    std::optional<std::string> mod_folder;

    /// Runs after every edit, undo and redo, once the file is written: the
    /// views apply the materials again.
    std::function<void()> changed;

    /// What the record is made of now, over every mounted mod.
    retroeng::render::Surface effective(int bank, int record) const;

    /// The save mod's own entry for the record; none when it has none.
    std::optional<retroeng::render::Surface> own(int bank, int record) const;

    /// Sets the save mod's entry for the record to `preset` (its tweaks kept);
    /// none removes the entry. Returns what was done, or why not.
    std::string set(int bank, int record,
                    std::optional<retroeng::render::SurfacePreset> preset);

    /// "metal", "metal (roughness 0.8)", or inherit.
    static std::string describe(
        const std::optional<retroeng::render::Surface>& surface);

    /// Adds material.get and material.set to `registry`.
    void add_commands(retroeng::commands::CommandRegistry& registry);

private:
    /// A materials.json written (or removed: it was not there before), then the
    /// views told.
    class FileCommand;

    std::optional<mods::MaterialTable> read() const;

    formats::GameKind game_;
};

}  // namespace skynet::editor
