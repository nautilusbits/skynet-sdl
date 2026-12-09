#pragma once

// What lies under a point of the view or of the world: the level's pick targets
// and its ground (with the Terrain mode's edits), the snapping honoured.

#include <optional>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"

namespace retroeng {
struct Vec2;
}
namespace skynet::formats {
struct MapEntity;
}

namespace skynet::editor {

class EditorCamera;
class EditorPrefs;
class LevelTerrain;
class ShownLevel;
class Viewport;

class ViewPicker {
public:
    ViewPicker(ShownLevel& shown, LevelTerrain& terrain, EditorCamera& camera,
               Viewport& viewport, const EditorPrefs& prefs);

    /// The ray through a point of the viewport.
    retroeng::editor::PickRay ray_at(const retroeng::Vec2& point);
    /// Where a drop goes: the ground, or the sprites/entities under `point`;
    /// null when neither is under it.
    std::optional<retroeng::Vec3> ground_under(const retroeng::Vec2& point);
    /// Where a pixel's ray first meets an entity or the ground, onto the floor
    /// under it when floor snap is on and on the grid when grid snap is (a
    /// placing click and a drop land there); null: nothing.
    std::optional<retroeng::Vec3> place_point(float x, float y, float width,
                                              float height);
    /// The height of the collision (or the ground) under a world point, the
    /// entity itself (exclude) left out.
    float floor_at(const retroeng::Vec3& at, std::optional<int> exclude);
    /// How far an entity's lowest point is below its position: a mesh's
    /// collision box as baked, else its lift.
    float foot_depth(const formats::MapEntity& entity);

private:
    ShownLevel& shown_;
    LevelTerrain& terrain_;
    EditorCamera& camera_;
    Viewport& viewport_;
    const EditorPrefs& prefs_;
};

}  // namespace skynet::editor
