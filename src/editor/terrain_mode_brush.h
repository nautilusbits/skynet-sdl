#pragma once

// Port of SkyNet.Edit/TerrainModeBrush.cs: the view's pointer as the brush
// reads it, the Terrain mode's brush (tool, radius, strength, falloff and the
// stroke state machine) and the brush's geometry over the heightfield (world
// <-> cell, the pointer's ray on the terrain, the chunks a change touches).

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/terrain_brush.h"
#include "editor/terrain_edit.h"
#include "editor/terrain_mode.h"

namespace skynet::editor {

using retroeng::Vec3;

/// The view's pointer as the brush reads it each frame: where it meets the
/// terrain (null: off it), the left button and the modifiers.
struct BrushInput {
    std::optional<Vec3> hit;
    bool left = false;
    bool shift = false;
    bool ctrl = false;
};

/// The Terrain mode's brush: tool, radius, strength, falloff, and the stroke
/// state machine.
///
///   LMB down on terrain -> begin_stroke -> dab each frame held -> LMB up ->
///   end_stroke (one undo step); Ctrl+LMB -> pick: Flatten takes the height,
///   Paint the tile (no stroke); Shift held -> Raise <-> Lower; Turn -> one
///   quarter turn of the clicked cell's tile per press.
class SculptBrush {
public:
    static constexpr float min_radius = 128.0f;
    static constexpr float max_radius = 16384.0f;
    static constexpr float radius_step = 1.25f;
    /// Raise / Lower / Noise at full strength, world units per second at the
    /// centre.
    static constexpr float sculpt_rate = 1600.0f;
    /// Smooth / Flatten at full strength: blend per second.
    static constexpr float blend_rate = 4.0f;

    TerrainTool tool = TerrainTool::Raise;
    float radius = 1024.0f;
    float strength = 0.5f;
    BrushFalloff falloff = BrushFalloff::Smooth;
    /// Flatten's height (world units); Ctrl+click picks it.
    float target = 0.0f;
    /// Paint's layer-2 byte; Ctrl+click picks it.
    int tile = 0;

    bool stroking() const { return stroking_; }

    /// The tool a frame applies: Shift turns Raise into Lower and back.
    TerrainTool effective(bool shift) const;

    /// ] key.
    void grow();

    /// [ key.
    void shrink();

    /// One frame of the pointer over the view, `dt` seconds after the last.
    void frame(TerrainModel& model, const BrushInput& input, float dt);

    /// Ends a stroke that is on (the mode left, the level changed).
    void end(TerrainModel& model);

    static std::string label(TerrainTool tool);

private:
    BrushDab dab(TerrainTool dab_tool, const Vec3& hit, float dt);

    /// Ctrl+click: the eyedropper of the tool on.
    void pick(TerrainModel& model, const std::optional<Vec3>& hit);

    bool was_down_ = false;
    bool picking_ = false;
    bool stroking_ = false;
    int seed_ = 0;
};

/// The brush's geometry over the heightfield: the ring, world <-> cell, the
/// pointer's ray on the terrain and the chunks a change touches.
/// World x = col*256, z = row*256 - 65536 (row 0 north); a cell's corners NW
/// (col, row) ... SE (col+1, row+1).
class BrushMath {
public:
    static constexpr float cell_size =
        static_cast<float>(formats::WldTerrain::world_per_cell);

    /// The distance from the centre where `falloff`'s weight is half: the
    /// brush ring's inner circle (e.g. Linear: half the radius; Constant: the
    /// rim).
    static float half_weight(float radius, BrushFalloff falloff);

    /// The world point of corner (col, row) at height `h`.
    static Vec3 world(int col, int row, float h);

    /// The cell under world (x, z); (-1, -1) off the field.
    static std::pair<int, int> cell_at(TerrainModel& model, float x,
                                       float z);

    /// The drawn ground's height at world (x, z): the cell's NW-SE triangle
    /// (clamped to the field).
    static float height_at(TerrainModel& model, float x, float z);

    /// Where a ray from `origin` along `direction` first meets the terrain's
    /// triangles (null: it misses the field). Walks the cells under the ray
    /// (2D DDA).
    static std::optional<Vec3> raycast(TerrainModel& model,
                                       const Vec3& origin,
                                       const Vec3& direction);

    /// The chunks (Terrain::chunk_cells cells square, index
    /// cz*across + cx) that `rect` touches on a field of `corners` corners.
    static std::vector<int> chunks(const GridRect& rect, int corners);

    static int chunks_across(int corners);

private:
    /// The slab test on one axis of the field [0, cells].
    static bool clip(float p, float d, int cells, float& t0, float& t1);

    /// The nearer hit of the cell's two triangles, in ray units.
    static std::optional<float> hit_cell(TerrainModel& model, int col,
                                         int row, const Vec3& origin,
                                         const Vec3& direction);

    /// Moller-Trumbore, both faces.
    static std::optional<float> triangle(const Vec3& origin,
                                         const Vec3& direction, const Vec3& a,
                                         const Vec3& b, const Vec3& c);

    static constexpr float z_origin =
        static_cast<float>(formats::WldTerrain::z_flip_k);
    static constexpr float epsilon = 1e-7f;
};

}  // namespace skynet::editor
