#pragma once

// Port of SkyNet.Edit/ModelViewer.cs: the editor's model and robot viewer (T2).
// The asset viewer's pane holds the playback (an AIS block by name, or the
// .3D's frames) and, for a robot, its enemy-table row and AI parameters as
// read-only property tables; the "Model Viewer" window shows the subject drawn
// by the game's EnemyRenderer in the viewport's look, turned by the mouse.
// The window shows a view target of its own (ViewerTarget): it docks, floats,
// goes to another monitor.
//
//   asset viewer pane -> controls() (anim, play, step, tables)
//   Model Viewer window -> picture -> render(), before Present: subject at
//   ViewerTarget::place() -> EnemyRenderer -> draw_view()

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "data/table_rows.h"
#include "editor/model_replace.h"
#include "editor/model_subject.h"
#include "editor/robot_model_edits.h"
#include "editor/viewer_target.h"
#include "gameplay/enemies/enemy_models.h"
#include "render/actors/enemy_renderer.h"
#include "assets/model_mesh.h"
#include "assets/mods/model_replacement.h"

namespace retroeng {
class VirtualFileSystem;
namespace render {
class Renderer;
}
}  // namespace retroeng

namespace skynet::formats {
class GameData;
}

namespace skynet {
class Level;
class TextureStore;
}  // namespace skynet

namespace skynet::editor {

/// The editor's side of the model viewer's mod actions (each one undo step,
/// through ModelReplace).
class ModelHost {
public:
    virtual ~ModelHost() = default;

    /// The save mod's folder; none: none chosen (File > Save As picks one).
    virtual std::optional<std::string> save_folder() const = 0;

    /// Asks for a folder and exports `model` as glTF (a robot's template beside
    /// it).
    virtual void export_model(const std::string& model) = 0;

    /// Asks for a .glb and makes it `model`'s replacement in the save mod.
    virtual void replace_model(const std::string& model, ModelTarget target) = 0;

    /// Deletes the save mod's replacement of `model`.
    virtual void remove_model(const std::string& model, ModelTarget target) = 0;

    /// Writes `model`'s sidecar in the save mod.
    virtual void set_sidecar(const std::string& model,
                             const mods::ModelSidecar& sidecar) = 0;

    /// `model`'s whole-robot replacement as the save mod has it, with the
    /// unsaved edits.
    virtual RobotModelState robot_state(const std::string& model) = 0;

    /// Asks for a folder and exports robot type `type`'s template there.
    virtual void export_robot(int type) = 0;

    /// Opens `model` in the assets viewer.
    virtual void open_model(const std::string& model) = 0;

    /// Whether the view draws the enhanced look (a replacement's materials
    /// need its lighting).
    virtual bool enhanced() = 0;

    /// Switches the view to the enhanced look.
    virtual void use_enhanced() = 0;
};

class ModelViewer {
public:
    static constexpr const char* window_id = "###ModelViewer";

    ModelViewer(retroeng::render::Renderer& renderer, formats::GameData& data);
    ~ModelViewer();

    ModelViewer(const ModelViewer&) = delete;
    ModelViewer& operator=(const ModelViewer&) = delete;

    /// The mod actions' side (replace, remove, export, sidecar); null: no
    /// buttons.
    void set_host(ModelHost* host) { host_ = host; }
    ModelHost* host() const { return host_; }

    /// Whether a replaced subject is drawn as the original (the comparison
    /// toggle).
    bool show_original() const { return show_original_; }
    void set_show_original(bool value) { show_original_ = value; }

    /// Whether the subject shown has a mod replacement in effect.
    bool replaced() const { return replaced_; }

    /// The Model Viewer window for the model a `sprite_models` row draws
    /// `row`'s sprite as (`height`: the sprite's, in units), placed as the game
    /// places it; a static model of the mounted mods' models/ (an animated one
    /// at rest).
    void sprite_model(const data::SpriteModelRow& row, float height);

    /// The asset viewer's pane for a .3D (`file`, "BOX.3D").
    void model_controls(const std::string& file);

    /// The asset viewer's pane for enemy type `type`.
    void robot_controls(const formats::AisData& ais, int type);

    /// The Model Viewer window, after the asset viewer (shown while its pane
    /// showed a model this frame).
    void window(const retroeng::Vec2& at, const retroeng::Vec2& size);

    /// Queues the subject into the frame (before Present, after the Viewport's
    /// view) at ViewerTarget::place(), drawn by the game's robot renderer with
    /// `level`'s palette (the game palette without a level) in the renderer's
    /// look, and the window's view of it.
    void render(const Level* level);

    /// Frees the window's view target (the viewer is made again for another
    /// data set).
    void release();

private:
    /// The sprite's model, standing on the origin as on the sprite's foot,
    /// turning and bobbing as in game.
    struct SpriteCache {
        std::string model;
        std::shared_ptr<retroeng::VirtualFileSystem> files;
        std::shared_ptr<const mods::ModelReplacement> replacement;
    };
    struct SpriteRead {
        std::shared_ptr<const mods::ModelReplacement> replacement;
        retroeng::Vec3 box_min;
        retroeng::Vec3 box_max;
    };
    /// The sidecar's fields as edited, the replacement they were read from, the
    /// frames as typed.
    struct Draft {
        mods::ModelSidecar sidecar;
        const mods::ModelReplacement* read = nullptr;
        std::string frames;
        std::optional<std::string> error;
    };

    // The subject for key, made when another is asked for; the camera back to
    // its start.
    void use(const std::string& key,
             const std::function<std::unique_ptr<ModelSubject>()>& make);

    // The playback: the block or the .3D's frames, play/pause, step, the step
    // slider.
    void controls();

    // Export, "Replace with 3D model...", "Remove replacement", the comparison
    // toggle and a prop's sidecar.
    void replacement(const std::string& model, ModelTarget target);
    static void actions(ModelHost& host, const std::string& name,
                        ModelTarget target,
                        const std::optional<std::string>& folder, bool own);

    // The whole robot's replacement: export, replace, revert, its state
    // (unsaved until File > Save) and who else it draws.
    void whole_robot(const formats::AisData& ais, int type,
                     const std::string& name);
    static void robot_actions(ModelHost& host, int type,
                              const std::string& name,
                              const std::optional<std::string>& folder,
                              RobotModelState state);
    // The clips the game plays for the robot's blocks: the replacement's by
    // name, or the names a replacement gives them.
    void clips(const std::string& name);
    // The robot's segments and wreck parts, each opening its .3D (its own
    // replacement there, for advanced use).
    void parts(const formats::AisData& ais, int type);
    // The sidecar's fields: each change written as one undo step (a drag when
    // let go); another mod's are read-only.
    void sidecar(const std::string& name,
                 const mods::ModelReplacement& read, bool own);
    // A field's row: its name, then the value's cell.
    static void row(const char* field);
    static void anim_combo(ModelSubject& subject);
    /// "walk: frames 5..20 (16 steps, 16 fps)".
    static std::string label(const enemies::RobotAnim& anim);

    // The 3D area: drag turns, the wheel zooms, a double-click puts the camera
    // back.
    void orbit();

    void render_sprite(const Level* level,
                       const data::SpriteModelRow& row, float height);
    // The row's model read from the mounted mods (again when they or the file
    // change) and its mesh for the level's palette.
    std::optional<SpriteRead> sprite_mesh(const Level* level,
                                          const data::SpriteModelRow& row);

    // Opens the window's view over the backdrop in the studio scene, the
    // camera orbiting the box's centre; End closes it.
    bool begin_view(const std::pair<retroeng::Vec3, retroeng::Vec3>& box);

    // The renderer for the shown level's palette and scope; no level: the game
    // palette.
    actors::EnemyRenderer* robot_view(const Level* level);

    // The shown level's palette; no level: the game palette (made once).
    std::optional<retroeng::render::TextureHandle> palette_of(
        const Level* level);

    retroeng::render::Renderer* renderer_ = nullptr;
    formats::GameData* data_ = nullptr;
    enemies::EnemyModels models_;
    ModelHost* host_ = nullptr;
    std::unique_ptr<ModelSubject> subject_;
    std::optional<std::string> subject_key_;
    // The camera about the subject's box centre: turned, raised, and how far
    // (x the fitting distance).
    float yaw_ = 0.6f;
    float pitch_ = 0.3f;
    float zoom_ = 1.0f;
    bool controls_shown_ = false;
    // The window's 3D picture.
    ViewerTarget view_;
    double last_time_ = -1.0;
    // The game's robot renderer, made again when the shown level (its palette,
    // its scope) changes.
    std::unique_ptr<actors::EnemyRenderer> robot_view_;
    std::unique_ptr<TextureStore> robot_textures_;
    const Level* robot_view_for_ = nullptr;
    bool robot_view_made_ = false;
    actors::RobotFrame frame_;
    // A sprite's mapped model (T3): the row, the sprite's height in units, its
    // mesh by the mods it was read from.
    std::optional<std::pair<data::SpriteModelRow, float>> sprite_;
    std::optional<SpriteCache> sprite_read_;
    std::optional<ModelMesh> sprite_mesh_;
    const Level* sprite_mesh_for_ = nullptr;
    bool sprite_mesh_made_ = false;
    std::optional<retroeng::render::TextureHandle> game_palette_;
    // The subject's mod replacement in effect (drawn in the enhanced look
    // unless the original is asked for).
    bool replaced_ = false;
    bool show_original_ = false;
    std::optional<Draft> draft_;
    // The window placed once this run (then where the user puts it); shown last
    // frame.
    bool placed_ = false;
    bool was_shown_ = false;
    // The title whose window the user closed (shown again for another subject).
    std::optional<std::string> closed_for_;
};

}  // namespace skynet::editor
