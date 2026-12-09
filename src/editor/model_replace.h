#pragma once

// Port of SkyNet.Edit/ModelReplace.cs: "Replace with 3D model..." and "Remove
// replacement" without UI (docs/modding.md, Models), the editor's one place
// writing a mod's model replacements (used by the Assets viewer and a level's
// Details panel). Every write is one undo step on the history given; `changed`
// runs after each do and undo (the app mounts the save mod again so the game's
// loaders read the files).
//
//   prop   X.glb -> mod/models/NAME.glb + mod/models/NAME.json (defaults; kept
//                   when there)
//   robot  X.glb -> mod/models/NAME.robot.glb
//   sprite X.glb -> mod/models/sprites/X.glb + a sprite_models row (Tables
//                   grid; Tables > Save writes it)

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "assets/mods/model_replacement.h"

namespace retroeng::editor {
class UndoStack;
}  // namespace retroeng::editor

namespace skynet::editor {

class TableGrid;

/// What a replacement stands in for: a DOS model (prop or robot segment) or a
/// whole robot.
enum class ModelTarget {
    /// models/NAME.glb + its sidecar models/NAME.json (ModelReplacement).
    Prop,
    /// models/NAME.robot.glb, no sidecar (RobotReplacement).
    Robot,
};

class ModelReplace {
public:
    /// "BOX.3D" or "BOX" -> "BOX".
    static std::string name_of(const std::string& model);

    /// The replacement's model file in a mod: "models/BOX.glb",
    /// "models/T800PST.robot.glb".
    static std::string glb_path(const std::string& model, ModelTarget target);

    /// A prop replacement's sidecar in a mod: "models/BOX.json".
    static std::string sidecar_path(const std::string& model);

    /// The mod files of a replacement (model file first).
    static std::vector<std::string> paths(const std::string& model,
                                          ModelTarget target);

    /// Whether the mod folder holds the replacement's model file.
    static bool has(const std::string& mod_folder, const std::string& model,
                    ModelTarget target);

    /// A new sidecar: fit to the DOS height, base on base; every frame of an
    /// animated model.
    static mods::ModelSidecar default_sidecar(int dos_frames);

    /// Copies `glb` in as `model`'s replacement (a prop also gets a default
    /// sidecar when the mod has none) as one undo step. Throws
    /// std::runtime_error when it is not a .glb the game reads.
    static std::string replace(retroeng::editor::UndoStack& history,
                               const std::string& mod_folder,
                               const std::string& model, ModelTarget target,
                               const std::string& glb, int dos_frames = 1,
                               std::function<void()> changed = {});

    /// Deletes the mod's replacement files as one undo step; "nothing" when it
    /// has none.
    static std::string remove(retroeng::editor::UndoStack& history,
                              const std::string& mod_folder,
                              const std::string& model, ModelTarget target,
                              std::function<void()> changed = {});

    /// The mod's own sidecar of `model` (defaults when only the model is
    /// there); null: no replacement.
    static std::optional<mods::ModelSidecar> read_sidecar(
        const std::string& mod_folder, const std::string& model);

    /// Writes `sidecar` as the mod's models/NAME.json (its comment, source and
    /// licence kept) as one undo step; checked as the game reads it first.
    static std::string set_sidecar(retroeng::editor::UndoStack& history,
                                   const std::string& mod_folder,
                                   const std::string& model,
                                   const mods::ModelSidecar& sidecar,
                                   std::function<void()> changed = {});

    /// A sprite drawn as `glb`: copied into models/sprites/, its sprite_models
    /// row pointed at it (one grid undo step; Tables > Save writes it).
    /// Returns what was said and the model's file name.
    static std::pair<std::string, std::string> sprite(
        TableGrid& grid, retroeng::editor::UndoStack& history,
        const std::string& mod_folder, const std::string& sprite,
        const std::string& glb);

    /// The sprite's sprite_models row back to the base (a billboard again
    /// unless a mod under maps it).
    static std::string remove_sprite(TableGrid& grid,
                                     retroeng::editor::UndoStack& history,
                                     const std::string& sprite);

    // ---- the sidecar's text ----

    /// A sidecar as JSON the game reads (ModelSidecar::parse); the free-text
    /// keys of `existing` (comment, source, licence) kept.
    static std::vector<std::uint8_t> sidecar_json(
        const mods::ModelSidecar& sidecar,
        const std::optional<std::vector<std::uint8_t>>& existing = std::nullopt);

    /// A frame list as typed: "all", or numbers and ranges ("0, 2-5").
    static std::string frames_text(const std::vector<int>& frames, bool all);

    /// Reads frames_text()'s form back, as the game would; std::invalid_argument
    /// when it does not.
    static std::pair<std::vector<int>, bool> parse_frames(std::string_view text);

private:
    class FilesEdit;

    /// The picked file, read as the game reads it.
    static std::vector<std::uint8_t> checked(const std::string& glb,
                                             ModelTarget target);

    /// A path relative to a mod folder, as the file system spells it.
    static std::string on_disk(const std::string& mod_folder,
                               const std::string& path);

    /// SpriteModelEdit::CopyIn: the file into models/sprites, its name there.
    static std::string copy_in(const std::string& glb,
                               const std::string& mod_folder);

    /// SpriteModelEdit::SetRow: point the sprite's row at the model.
    static std::string set_row(TableGrid& grid,
                               retroeng::editor::UndoStack& history,
                               const std::string& sprite,
                               const std::string& model);
};

}  // namespace skynet::editor
