#pragma once

// The editor's side of the model viewer (Port of
// SkyNet.Edit/EditorApp.Models.cs): replace, remove, sidecar, the
// original/replacement toggle, each write one undo step through ModelReplace;
// the whole robots' unsaved replacements.

#include <optional>
#include <string>

#include "editor/model_replace.h"
#include "editor/model_viewer.h"
#include "editor/robot_model_edits.h"

namespace retroeng::commands {
class CommandRegistry;
}
namespace skynet::mods {
struct ModelSidecar;
}

namespace skynet::editor {

class AssetActions;
class EditorSession;
class EditorViewers;
class EditorWindow;
class MissionOpener;
class ModMounts;
class ModelViewer;
class SaveSlot;
struct ViewChoices;

class ModelViewerHost : public ModelHost {
public:
    ModelViewerHost(EditorSession& session, SaveSlot& save_slot,
                    ModMounts& mods, ViewChoices& view, MissionOpener& opener,
                    EditorWindow& window, AssetActions& assets,
                    EditorViewers& viewers,
                    retroeng::commands::CommandRegistry& commands);

    /// The model viewer's mod side (C# ModelsFor): the editor its host and its
    /// commands registered.
    void attach(ModelViewer& viewer);
    /// A replacement written or taken back: the mod mounted again and the
    /// browser refreshed.
    void models_changed();

    // ModelHost
    std::optional<std::string> save_folder() const override;
    void export_model(const std::string& model) override;
    void replace_model(const std::string& model, ModelTarget target) override;
    void remove_model(const std::string& model, ModelTarget target) override;
    void set_sidecar(const std::string& model,
                     const mods::ModelSidecar& sidecar) override;
    RobotModelState robot_state(const std::string& model) override;
    void export_robot(int type) override;
    void open_model(const std::string& model) override;
    bool enhanced() override;
    void use_enhanced() override;

private:
    /// model.replace / robot.replace: the .glb into the save mod as one undo
    /// step, the mod mounted again.
    std::string model_replace(const std::string& model, ModelTarget target,
                              const std::string& glb);
    /// model.replace for a whole robot: staged unsaved (one undo step), the
    /// mods mounted again.
    std::string robot_replace(const std::string& model,
                              const std::string& file);
    /// robot.revert / robot.remove: the save mod's replacement staged out (one
    /// undo step).
    std::string robot_revert(const std::string& model);
    /// robot.gltf: robot type `word`'s template (whatever segments it has)
    /// written as NAME.robot.glb into `dir`.
    std::string robot_gltf(const std::string& word, const std::string& dir);
    /// model.remove.
    std::string model_remove(const std::string& model, ModelTarget target);
    /// model.sidecar: one field of the save mod's sidecar changed.
    std::string model_sidecar(const std::string& model,
                              const std::string& field,
                              const std::string& value);
    /// Writes a sidecar into the save mod as one undo step.
    std::string sidecar_write(const std::string& model,
                              const mods::ModelSidecar& sidecar);
    /// model.original on|off.
    std::string model_original(const std::string& state);
    /// A robot's model by its root model's name or its enemy type
    /// ("37" -> T800PST).
    std::string robot_model(const std::string& word) const;
    /// A robot edit staged, undone or saved: the mods mounted again (the
    /// viewer and the level's robots redraw).
    void robot_models_changed();

    EditorSession& session_;
    SaveSlot& save_slot_;
    ModMounts& mods_;
    ViewChoices& view_;
    MissionOpener& opener_;
    EditorWindow& window_;
    AssetActions& assets_;
    EditorViewers& viewers_;
    retroeng::commands::CommandRegistry& commands_;
};

}  // namespace skynet::editor
