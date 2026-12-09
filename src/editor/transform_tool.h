#pragma once

// The transform gizmo (Port of SkyNet.Edit/EditorApp.Gizmo.cs): translate and
// rotate handles on the selected entity (W/E, the toolbar), its drags set-field
// commands on the document, the snapping.

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "retroeng/core/math.h"
#include "retroeng/editor/transform_gizmo.h"
#include "editor/entity_drag.h"

namespace retroeng::editor {
class TransformGizmo;
struct PickRay;
}  // namespace retroeng::editor
namespace skynet::formats {
struct MapEntity;
}

namespace skynet::editor {

class EditorCamera;
class EditorPrefs;
class EditorSession;
class EditorWindow;
class PrefsFile;
class Selection;
class SelectionEdits;
class ViewPicker;
class Viewport;

class TransformTool {
public:
    TransformTool(EditorSession& session, Selection& selection,
                  SelectionEdits& edits, ViewPicker& picker,
                  EditorCamera& camera, Viewport& viewport,
                  EditorWindow& window, EditorPrefs& prefs,
                  PrefsFile& prefs_file);
    ~TransformTool();

    /// The left button on a handle starts a drag, held moves it, released ends
    /// it (one undo step).
    void input();
    /// The translate and rotate gizmo on the selected entity (W/E, the
    /// toolbar), its drags as set-field commands on the document, the snapping,
    /// the editable position and angles, and the shown level built again
    /// (debounced) once its layer's edits change.
    void draw();
    /// W/E/L/End when the keyboard is the view's and the camera is not flying
    /// (right mouse held).
    void keys();
    /// The main menu's Move/Rotate, Local/World and snapping boxes.
    void toolbar();
    /// View > Snapping.
    void snap_menu();

    /// Before the level's mark: a re-bake releases what is made after it.
    void make();

    retroeng::editor::GizmoMode mode() const { return gizmo_mode_; }
    void set_mode(retroeng::editor::GizmoMode mode) { gizmo_mode_ = mode; }

    bool dragging() const { return drag_.has_value(); }
    /// The drag let go, its edits kept.
    void cancel() { drag_.reset(); }
    /// The document is another one.
    void forget();
    /// A click on a handle drags, it does not pick.
    bool takes_click();

private:
    /// A drag of several entities in the outliner's selection: where each
    /// started (by MAP offset) and where the pointer took them.
    struct GroupDrag {
        std::string layer;
        std::map<int, retroeng::Vec3> starts;
        retroeng::Vec3 from;
    };

    void toggle_space();
    /// A translate drag's group: Alt held duplicates the selection and drags
    /// the copies; a multi-selection moves together. Empty: the primary alone
    /// (EntityDrag).
    std::optional<GroupDrag> begin_group(const formats::MapEntity& entity);
    /// The group moved by what the drag gives the primary (one step, merged
    /// frame by frame).
    void drag_group(const retroeng::editor::PickRay& ray);

    EditorSession& session_;
    Selection& selection_;
    SelectionEdits& edits_;
    ViewPicker& picker_;
    EditorCamera& camera_;
    Viewport& viewport_;
    EditorWindow& window_;
    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    std::unique_ptr<retroeng::editor::TransformGizmo> transform_gizmo_;
    retroeng::editor::GizmoMode gizmo_mode_ =
        retroeng::editor::GizmoMode::Translate;
    std::optional<EntityDrag> drag_;
    /// The entities of the selection dragged together (the rest follow the
    /// primary's gizmo).
    std::optional<GroupDrag> group_drag_;
    int gizmo_hot_ = -1;
    bool left_was_down_ = false;
    /// The drag's last frame used the view's click: the pick is skipped.
    bool drag_consumed_click_ = false;
};

}  // namespace skynet::editor
