#pragma once

// Port of SkyNet.Edit/RobotModelEdits.cs: a robot's whole-model replacement as
// the save mod has it, with the unsaved edits.
//
// "Replace with glTF..." and "Revert to original" of a whole robot
// (docs/modding.md, Robot template), unsaved: each one undo step held in
// memory, seen by the game at once through overlay() (the edits on the save
// mod's mount, at its rank), written by save() (File > Save) as
// models/NAME.robot.glb.
//
//   replace(X.glb | X.gltf) -> pending[NAME] = glb -+
//   revert                  -> pending[NAME] = none +-changed->overlay->mods (preview)
//   undo / redo             -> pending as it was    -+
//
// A pending value equal to the save mod's file is dropped: nothing to save.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/mod_stack.h"
#include "retroeng/core/vfs_path.h"

namespace retroeng::editor {
class UndoStack;
}

namespace skynet::editor {

/// A robot's whole-model replacement as the save mod has it, with the unsaved
/// edits.
enum class RobotModelState {
    None,      ///< The save mod has none (another mod may).
    Saved,     ///< Its file is in the save mod.
    Unsaved,   ///< A replacement File > Save writes.
    Reverted,  ///< The saved file File > Save deletes (the DOS robot shown).
};

class RobotModelEdits {
public:
    using Bytes = std::vector<std::uint8_t>;

    /// The save mod's folder (none: nothing can be staged).
    std::optional<std::string> mod_folder;

    /// Raised after each change of the pending edits (do, undo, save).
    std::function<void()> changed;

    /// Whether File > Save has something to write.
    bool dirty() const { return !pending_.empty(); }

    /// `model`'s replacement state in the save mod.
    RobotModelState state_of(const std::string& model) const;

    /// Stages `file` (.glb, or .gltf packed with its files) as `model`'s whole
    /// robot, one undo step. std::runtime_error when the game would not read
    /// it. Returns what the editor says.
    std::string replace(retroeng::editor::UndoStack& history,
                        const std::string& model,
                        const std::filesystem::path& file);

    /// Stages the save mod's replacement of `model` out (the DOS robot), one
    /// undo step.
    std::string revert(retroeng::editor::UndoStack& history,
                       const std::string& model);

    /// Writes the pending edits into the save mod; returns the paths written
    /// or deleted.
    std::vector<std::string> save();

    /// The pending edits as the save mod `save_mod`'s overlay: a replaced
    /// robot's file served, a reverted one hidden.
    retroeng::ModOverlay overlay(const std::string& save_mod) const;

private:
    struct Less {
        bool operator()(const std::string& left, const std::string& right) const {
            return retroeng::vfs_path::compare_ignore_case(left, right) < 0;
        }
    };
    // Model name -> the file Save leaves (nothing: none).
    using Pending = std::map<std::string, std::optional<Bytes>, Less>;

    class Stage;

    // What the robot is now: pending, else the save mod's file.
    std::optional<Bytes> effective(const std::string& name) const;

    std::optional<Bytes> on_disk(const std::string& name) const;

    // The robot's file as it should be after Save; equal to the disk: nothing
    // pending.
    void set(const std::string& name, std::optional<Bytes> glb);

    std::string folder() const;

    // The picked file as one .glb the game reads as a whole robot.
    static Bytes checked(const std::filesystem::path& file);

    Pending pending_;
};

}  // namespace skynet::editor
