#pragma once

// Port of SkyNet.Edit/EntityDrag.cs: a gizmo drag of an entity turned into
// set-field commands on the EditDocument. Every update sets x, y, z (translate)
// or pitch, yaw, roll (rotate) from where the drag began, so the document merges
// them into one step, closed by end(): one undo per drag. World positions are
// DOS's (x, -y, -z); angles are 11-bit units as BehaviourModel::placement turns
// them.

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"
#include "retroeng/editor/transform_gizmo.h"
#include "formats/map_file.h"

namespace skynet::editor {

class EditDocument;

/// The snapping a drag applies: position to a grid (DOS units), angles to a
/// step of 11-bit units, and a moved entity onto the floor under it.
struct SnapSettings {
    bool grid = false;
    int grid_size = 64;
    bool angle = false;
    int angle_step = 128;
    bool floor = false;
};

class EntityDrag {
public:
    /// The units of a full turn (DOS 11-bit angles).
    static constexpr int angle_units = 2048;

    /// A drag of handle `axis` begun by `ray`; null when the entity is not in
    /// the layer's map. `floor`: the floor's height under a world point.
    static std::optional<EntityDrag> begin(
        EditDocument& doc, const std::string& layer, int key,
        retroeng::editor::GizmoMode mode, retroeng::editor::GizmoSpace space,
        int axis, const retroeng::editor::PickRay& ray, SnapSettings snap,
        std::function<std::optional<float>(const retroeng::Vec3&)> floor = {});

    /// The entity's rotation (no translation) from 11-bit (pitch, yaw, roll).
    static retroeng::Mat4 rotation(int pitch, int yaw, int roll);

    /// Whether an entity turns (a placed mesh has angles; lights, sprites and
    /// markers do not).
    static bool turns(const formats::MapEntity& entity);

    /// The gizmo's three unit axes for an entity.
    static std::array<retroeng::Vec3, 3> axes(
        retroeng::editor::GizmoMode mode, retroeng::editor::GizmoSpace space,
        const formats::MapEntity& entity);

    /// An entity's position or angle field.
    static int current(const formats::MapEntity& entity,
                       const std::string& field);

    int axis() const { return axis_; }
    retroeng::editor::GizmoMode mode() const { return mode_; }
    retroeng::editor::GizmoSpace space() const { return space_; }
    int key() const { return key_; }
    const std::string& layer() const { return layer_; }

    /// The fields the pointer's ray puts on the entity now (not yet set).
    std::map<std::string, int> fields_for(const retroeng::editor::PickRay& ray);

    /// The position fields of a world point.
    std::map<std::string, int> position(const retroeng::Vec3& world);

    /// The angle fields after turning the dragged ring by `units` (11-bit,
    /// right-handed about its axis), snapped to the angle step when that is on.
    std::map<std::string, int> turn(int units);

    /// Moves the drag to `ray`: the entity's fields set when they change (one
    /// merged step for the whole drag). True when something was set.
    bool update(const retroeng::editor::PickRay& ray);

    /// Sets `fields` on the entity when they differ from what it has now.
    bool apply(const std::map<std::string, int>& fields);

    /// Ends the drag: the next edit is a step of its own.
    void end();

private:
    EntityDrag(EditDocument& doc, std::string layer, int key,
               retroeng::editor::GizmoMode mode,
               retroeng::editor::GizmoSpace space, int axis,
               const formats::MapEntity& start, SnapSettings snap,
               std::function<std::optional<float>(const retroeng::Vec3&)> floor,
               const retroeng::editor::PickRay& ray);

    /// The document the drag edits (a pointer, so a drag is assignable).
    EditDocument* doc_;
    std::string layer_;
    int key_ = 0;
    retroeng::editor::GizmoMode mode_;
    retroeng::editor::GizmoSpace space_;
    int axis_ = 0;
    retroeng::Vec3 origin_;
    retroeng::Vec3 axis_dir_;
    formats::MapEntity start_;
    SnapSettings snap_;
    std::function<std::optional<float>(const retroeng::Vec3&)> floor_;
    float from_ = 0.0f;
    float last_angle_ = 0.0f;
    float turned_ = 0.0f;
};

}  // namespace skynet::editor
