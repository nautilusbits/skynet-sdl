#pragma once

// The Terrain mode (Unreal's Landscape mode cut down, Port of
// SkyNet.Edit/EditorApp.Terrain.cs): the toolbar toggle (Shift+2, Shift+1 back
// to selecting), the brush under the pointer and the edited field drawn live.
//
//   pointer -> ray -> BrushMath::raycast -> SculptBrush::frame -> model
//             (one undo step per stroke)                            |
//   draw <- TerrainModeView (dirty chunks rebuilt, ring) <- take_dirty <-+

#include <memory>
#include <optional>

#include "retroeng/core/math.h"
#include "editor/terrain_mode.h"
#include "editor/terrain_mode_brush.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class LevelTerrain;
class TerrainActions;
class ViewPicker;
class Viewport;

class TerrainTools {
public:
    TerrainTools(LevelTerrain& terrain, ViewPicker& picker, Viewport& viewport);

    void set_mode(bool on);
    /// The brush for this frame; true when the Terrain mode has the left button
    /// (no picks, no gizmo).
    bool input(float dt);
    void draw();
    void toolbar();
    /// Shift+1/2 the mode; in it [ ] the radius. Not while typing or flying.
    void keys();
    TerrainActions& actions();
    void register_commands(retroeng::commands::CommandRegistry& commands);

    /// The Terrain mode is on.
    bool on() const { return terrain_mode_; }
    SculptBrush& brush() { return brush_; }
    GenerateSettings& generate() { return generate_; }

private:
    LevelTerrain& terrain_;
    ViewPicker& picker_;
    Viewport& viewport_;
    bool terrain_mode_ = false;
    bool terrain_blocked_ = false;
    SculptBrush brush_;
    std::unique_ptr<TerrainActions> terrain_actions_;
    std::optional<retroeng::Vec3> terrain_hit_;
    /// terrain.cursor: the pointer pixel for scripted runs.
    std::optional<retroeng::Vec2> terrain_cursor_;
    GenerateSettings generate_{1, 0.5f, 0.0f, 2400.0f};
};

}  // namespace skynet::editor
