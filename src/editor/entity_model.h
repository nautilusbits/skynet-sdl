#pragma once

// Port of SkyNet.Edit/EntityModel.cs: what model an entity draws, as a mod
// replaces it (a prop's DOS model, a robot type's, a sprite's row), and its
// "Replace model..." / "Remove replacement", through ModelReplace (the one
// service writing replacements, the Assets viewer's too).
//
//   prop    "BOX"      -> models/BOX.glb + models/BOX.json
//   robot   "FLENCER"  -> models/FLENCER.robot.glb  (the robot type's model:
//                          every robot of it)
//   sprite  "214/007"  -> models/sprites/X.glb + a sprite_models row

#include <functional>
#include <optional>
#include <string>

#include "editor/model_replace.h"

namespace retroeng::editor {
class UndoStack;
}  // namespace retroeng::editor

namespace skynet::formats {
class MapFile;
struct MapEntity;
}  // namespace skynet::formats

namespace skynet::editor {

class TableGrid;

enum class ModelSlot { None, Prop, Robot, Sprite };

struct EntityModel {
    ModelSlot slot = ModelSlot::None;
    std::string name;

    /// `entity`'s model; `robot_model` gives a robot type's model file (null:
    /// none).
    static EntityModel of(
        const formats::MapFile& map, const formats::MapEntity& entity,
        const std::function<std::optional<std::string>(int)>& robot_model);

    /// Whether the save mod (`mod_folder`, or the sprite grid) replaces it.
    bool replaced(const std::string& mod_folder,
                  const TableGrid* sprites) const;

    /// Puts `glb` in as the replacement, one undo step; `dos_frames`: the DOS
    /// model's frames (a prop's new sidecar covers them all). Throws
    /// std::runtime_error when it does not read.
    std::string replace(retroeng::editor::UndoStack& history,
                        const std::string& mod_folder, const std::string& glb,
                        TableGrid* sprites, int dos_frames = 1,
                        std::function<void()> changed = {}) const;

    /// Takes the save mod's replacement out, one undo step.
    std::string remove(retroeng::editor::UndoStack& history,
                       const std::string& mod_folder, TableGrid* sprites,
                       std::function<void()> changed = {}) const;
};

}  // namespace skynet::editor
