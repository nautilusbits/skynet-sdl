#include "editor/view_picker.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

#include "retroeng/editor/snap.h"
#include "retroeng/physics/height_field.h"
#include "editor/editor_camera.h"
#include "editor/editor_prefs.h"
#include "editor/entity_arrange.h"
#include "editor/entity_picking.h"
#include "editor/level_terrain.h"
#include "editor/shown_level.h"
#include "editor/viewport.h"
#include "formats/map_file.h"
#include "render/level.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

namespace {

using formats::MapEntityVariant;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::editor::Picker;
using retroeng::editor::PickRay;
using retroeng::editor::Snap;

}  // namespace

ViewPicker::ViewPicker(ShownLevel& shown, LevelTerrain& terrain,
                       EditorCamera& camera, Viewport& viewport,
                       const EditorPrefs& prefs)
    : shown_(shown),
      terrain_(terrain),
      camera_(camera),
      viewport_(viewport),
      prefs_(prefs) {}

retroeng::editor::PickRay ViewPicker::ray_at(const retroeng::Vec2& point) {
    return camera_.ray(viewport_.area(), point);
}

std::optional<Vec3> ViewPicker::ground_under(const Vec2& point) {
    if (shown_.picking() == nullptr || shown_.level() == nullptr) {
        return std::nullopt;
    }

    const PickRay ray = ray_at(point);
    float distance = std::numeric_limits<float>::max();
    if (const std::optional<retroeng::editor::PickHit> hit =
            Picker::nearest(ray, shown_.picking()->targets())) {
        distance = hit->distance;
    }
    if (const retroeng::physics::HeightField* field =
            shown_.level()->outdoor() ? terrain_.ground_field() : nullptr) {
        distance =
            std::min(distance, EntityPicking::ground_distance(ray, *field));
    }
    if (distance == std::numeric_limits<float>::max()) {
        return std::nullopt;
    }

    Vec3 at = ray.at(distance);
    if (prefs_.snap_grid) {
        const float size = static_cast<float>(prefs_.grid_size);
        at = Vec3{Snap::grid(at.x, size), at.y, Snap::grid(at.z, size)};
    }
    if (prefs_.snap_floor) {
        const float floor = floor_at(at, std::nullopt);
        if (!std::isnan(floor)) {
            at.y = floor;
        }
    }
    return at;
}

std::optional<retroeng::Vec3> ViewPicker::place_point(float x, float y,
                                                      float width,
                                                      float height) {
    (void)width;
    (void)height;
    if (!shown_.picking() || !shown_.level()) {
        return std::nullopt;
    }

    const retroeng::editor::PickRay ray = ray_at(retroeng::Vec2{x, y});
    std::optional<retroeng::Vec3> point = shown_.picking()->surface(
        ray, shown_.level()->outdoor() ? terrain_.ground_field() : nullptr);
    if (!point) {
        return std::nullopt;
    }

    if (prefs_.snap_grid) {
        const float size = static_cast<float>(prefs_.grid_size);
        point->x = retroeng::editor::Snap::grid(point->x, size);
        point->z = retroeng::editor::Snap::grid(point->z, size);
    }
    if (prefs_.snap_floor) {
        const float floor = floor_at(*point, -1);
        point->y = floor;
    }
    return point;
}

float ViewPicker::floor_at(const Vec3& at, std::optional<int> exclude) {
    if (shown_.picking() == nullptr) {
        return std::numeric_limits<float>::quiet_NaN();
    }

    std::function<std::optional<float>(const PickRay&)> ground;
    const retroeng::physics::HeightField* field =
        shown_.level() && shown_.level()->outdoor() ? terrain_.ground_field()
                                                    : nullptr;
    if (field != nullptr) {
        ground = [field](const PickRay& ray) {
            const float distance = EntityPicking::ground_distance(ray, *field);
            if (distance < std::numeric_limits<float>::max()) {
                return std::optional<float>(distance);
            }
            return std::optional<float>();
        };
    }

    const std::optional<float> floor =
        Snap::floor(at, shown_.picking()->targets(), exclude, 32.0f, ground);
    // The header returns a plain float: no floor under the point is NaN.
    return floor.value_or(std::numeric_limits<float>::quiet_NaN());
}

float ViewPicker::foot_depth(const formats::MapEntity& entity) {
    if (entity.variant() == MapEntityVariant::Mesh &&
        shown_.picking() != nullptr && shown_.level() != nullptr) {
        const retroeng::editor::PickTarget* target =
            shown_.picking()->target(entity.file_offset);
        if (target != nullptr && !target->triangles.empty()) {
            if (const formats::MapEntity* shown =
                    shown_.level()->map().try_get_entity_at(
                        entity.file_offset)) {
                return behaviour::BehaviourModel::position(*shown).y -
                       target->min.y;
            }
        }
    }
    return static_cast<float>(
        EntityArrange::lift(static_cast<int>(entity.variant())));
}

}  // namespace skynet::editor
