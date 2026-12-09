#include "editor/entity_drag.h"

#include <cmath>
#include <string>
#include <utility>

#include "retroeng/editor/snap.h"
#include "editor/edit_document.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {
namespace {

using retroeng::Vec3;
using retroeng::editor::GizmoMode;
using retroeng::editor::GizmoSpace;
using retroeng::editor::Snap;
using retroeng::editor::TransformGizmo;

Vec3 unit(Vec3 v) {
    const float length_squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (length_squared <= 1e-12f) {
        return v;
    }
    const float inverse = 1.0f / std::sqrt(length_squared);
    return Vec3{v.x * inverse, v.y * inverse, v.z * inverse};
}

int round_int(float value) {
    return static_cast<int>(std::lround(value));
}

}  // namespace

EntityDrag::EntityDrag(
    EditDocument& doc, std::string layer, int key, GizmoMode mode,
    GizmoSpace space, int axis, const formats::MapEntity& start,
    SnapSettings snap, std::function<std::optional<float>(const Vec3&)> floor,
    const retroeng::editor::PickRay& ray)
    : doc_(&doc),
      layer_(std::move(layer)),
      key_(key),
      mode_(mode),
      space_(space),
      axis_(axis),
      start_(start),
      snap_(snap),
      floor_(std::move(floor)) {
    origin_ = behaviour::BehaviourModel::position(start);
    axis_dir_ = axes(mode, space, start)[static_cast<std::size_t>(axis)];
    from_ = mode == GizmoMode::Translate
                ? TransformGizmo::axis_parameter(ray, origin_, axis_dir_)
                : TransformGizmo::ring_angle(ray, origin_, axis_dir_).value_or(0.0f);
    last_angle_ = from_;
    // A drag never merges into the edit before it.
    doc_->end_drag();
}

std::optional<EntityDrag> EntityDrag::begin(
    EditDocument& doc, const std::string& layer, int key, GizmoMode mode,
    GizmoSpace space, int axis, const retroeng::editor::PickRay& ray,
    SnapSettings snap,
    std::function<std::optional<float>(const Vec3&)> floor) {
    const formats::MapEntity* e = doc.map(layer).try_get_entity_at(key);
    if (e == nullptr) {
        return std::nullopt;
    }
    return EntityDrag(doc, layer, key, mode, space, axis, *e, snap,
                      std::move(floor), ray);
}

retroeng::Mat4 EntityDrag::rotation(int pitch, int yaw, int roll) {
    return behaviour::BehaviourModel::placement(
        Vec3(static_cast<float>(pitch), static_cast<float>(yaw),
             static_cast<float>(roll)),
        Vec3(0.0f, 0.0f, 0.0f));
}

bool EntityDrag::turns(const formats::MapEntity& entity) {
    return entity.variant() == formats::MapEntityVariant::Mesh;
}

std::array<Vec3, 3> EntityDrag::axes(GizmoMode mode, GizmoSpace space,
                                     const formats::MapEntity& entity) {
    if (space == GizmoSpace::World || !turns(entity)) {
        return {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)};
    }

    if (mode == GizmoMode::Translate) {
        const retroeng::Mat4 r = rotation(entity.pitch, entity.yaw, entity.roll);
        return {unit(r.transform_direction(Vec3(1, 0, 0))),
                unit(r.transform_direction(Vec3(0, 1, 0))),
                unit(r.transform_direction(Vec3(0, 0, 1)))};
    }

    const retroeng::Mat4 roll = retroeng::Mat4::create_rotation_z(
        -Snap::to_radians(static_cast<float>(entity.roll), angle_units));
    const retroeng::Mat4 pitch_roll =
        retroeng::Mat4::create_rotation_x(
            Snap::to_radians(static_cast<float>(entity.pitch), angle_units)) *
        roll;
    return {unit(roll.transform_direction(Vec3(1, 0, 0))),
            unit(pitch_roll.transform_direction(Vec3(0, 1, 0))),
            Vec3(0, 0, 1)};
}

std::map<std::string, int> EntityDrag::fields_for(
    const retroeng::editor::PickRay& ray) {
    if (mode_ == GizmoMode::Translate) {
        float t = TransformGizmo::axis_parameter(ray, origin_, axis_dir_) - from_;
        if (snap_.grid && space_ == GizmoSpace::Local && turns(start_)) {
            t = Snap::grid(t, static_cast<float>(snap_.grid_size));
        }
        return position(origin_ + axis_dir_ * t);
    }

    if (const std::optional<float> a =
            TransformGizmo::ring_angle(ray, origin_, axis_dir_)) {
        turned_ += TransformGizmo::angle_delta(last_angle_, *a);
        last_angle_ = *a;
    }

    return turn(Snap::to_units(turned_, angle_units));
}

std::map<std::string, int> EntityDrag::position(const Vec3& world) {
    int x = round_int(world.x);
    int y = round_int(-world.y);
    int z = round_int(-world.z);
    if (snap_.grid &&
        (space_ == GizmoSpace::World || !turns(start_))) {
        switch (axis_) {
            case 0: x = Snap::grid(x, snap_.grid_size); break;
            case 1: y = Snap::grid(y, snap_.grid_size); break;
            default: z = Snap::grid(z, snap_.grid_size); break;
        }
    }

    const bool vertical = std::abs(axis_dir_.y) > 0.99f;
    if (snap_.floor && !vertical && floor_) {
        if (const std::optional<float> floor_y =
                floor_(Vec3(static_cast<float>(x), static_cast<float>(-y),
                            static_cast<float>(-z)))) {
            y = round_int(-*floor_y);
        }
    }

    return {{"x", x}, {"y", y}, {"z", z}};
}

std::map<std::string, int> EntityDrag::turn(int units) {
    int pitch = start_.pitch;
    int yaw = start_.yaw;
    int roll = start_.roll;
    auto next = [&](int start, int delta) {
        return snap_.angle ? Snap::angle(start + delta, snap_.angle_step,
                                         angle_units)
                           : Snap::wrap_angle(start + delta, angle_units);
    };
    switch (axis_) {
        case 0: pitch = next(pitch, units); break;
        case 1: yaw = next(yaw, units); break;
        // Placement turns by -roll about Z.
        default: roll = next(roll, -units); break;
    }
    return {{"pitch", pitch}, {"yaw", yaw}, {"roll", roll}};
}

bool EntityDrag::update(const retroeng::editor::PickRay& ray) {
    return apply(fields_for(ray));
}

bool EntityDrag::apply(const std::map<std::string, int>& fields) {
    const formats::MapEntity* now = doc_->map(layer_).try_get_entity_at(key_);
    if (now == nullptr) {
        return false;
    }
    bool differs = false;
    for (const auto& [field, value] : fields) {
        if (current(*now, field) != value) {
            differs = true;
            break;
        }
    }
    if (!differs) {
        return false;
    }

    doc_->set_fields(layer_, key_, fields, std::nullopt,
                    mode_ == GizmoMode::Translate ? "Move" : "Rotate");
    return true;
}

void EntityDrag::end() { doc_->end_drag(); }

int EntityDrag::current(const formats::MapEntity& entity,
                        const std::string& field) {
    if (field == "x") return entity.x;
    if (field == "y") return entity.y;
    if (field == "z") return entity.z;
    if (field == "pitch") return entity.pitch;
    if (field == "yaw") return entity.yaw;
    if (field == "roll") return entity.roll;
    throw std::invalid_argument(field +
                                " is not a position or angle field");
}

}  // namespace skynet::editor
