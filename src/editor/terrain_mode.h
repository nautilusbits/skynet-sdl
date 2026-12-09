#pragma once

// Port of SkyNet.Edit/TerrainMode.cs: the Terrain mode's tools, the brush dab
// the view sends, a preview height field, the narrow interface the mode needs
// of the edited terrain, and the panel's file and generator commands (a staged
// field shown as a preview, applied as one undo step or discarded).

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/terrain_brush.h"
#include "editor/terrain_edit.h"

namespace skynet::formats {
class WldTerrain;
}

namespace skynet::editor {

using retroeng::Vec2;

/// The Terrain mode's tools (Unreal's Landscape mode, cut down).
enum class TerrainTool {
    Raise,
    Lower,
    Smooth,
    Flatten,
    Noise,
    Paint,
    Turn,
};

/// One application of the brush. `centre` is world (x, z); `radius` world
/// units; `falloff` how the weight fades to the rim (TerrainBrush::weight).
/// `amount` per tool: Raise / Lower / Noise world units at the centre,
/// Smooth / Flatten the blend (0..1) toward the smoothed or `target` height,
/// Paint / Turn 1. `tile` is Paint's layer-2 byte (tile, turn), `seed` Noise's
/// per-stroke seed. Turn turns the tile of the cell under the centre a
/// quarter.
struct BrushDab {
    TerrainTool tool = TerrainTool::Raise;
    Vec2 centre;
    float radius = 0.0f;
    BrushFalloff falloff = BrushFalloff::Smooth;
    float amount = 0.0f;
    float target = 0.0f;
    int tile = 0;
    int seed = 0;
};

/// Corner heights (world units, size x size corners) not yet applied: an
/// import or a generated field.
struct HeightGrid {
    int size = 0;
    std::vector<float> heights;

    float at(int col, int row) const {
        return heights[static_cast<std::size_t>(row) *
                           static_cast<std::size_t>(size) +
                       static_cast<std::size_t>(col)];
    }
};

/// Generate...'s inputs: `roughness` 0 (rolling) .. 1 (jagged), heights in
/// world units.
struct GenerateSettings {
    int seed = 0;
    float roughness = 0.0f;
    float min_height = 0.0f;
    float max_height = 0.0f;
};

/// What the Terrain mode needs of the terrain model (the WLD being edited).
/// Kept narrow so the UI is tested against a fake; the model owns the edits,
/// their undo steps and the save.
///
///   SculptBrush -> begin_stroke / dab... / end_stroke -> model -> one undo
///   step per stroke; TerrainModeView <- take_dirty (cells changed, undo/redo
///   too) <- model; TerrainActions -> import_png / import_mesh / generate ->
///   HeightGrid -> apply -> model.
class TerrainModel {
public:
    virtual ~TerrainModel() = default;

    /// Corners across (and down) the field; cells are one fewer.
    virtual int corners() const = 0;

    /// Corner height, world units (Y up).
    virtual float height(int col, int row) const = 0;

    /// The cell's layer-2 byte (tile in bits 0-5, turn in 6-7).
    virtual int tile(int col, int row) = 0;

    /// The ground as the game loads it (drawing, picking, collision); null for
    /// a size it does not take.
    virtual const formats::WldTerrain* ground() = 0;

    /// Opens a stroke: its dabs are one undo step named `label`.
    virtual void begin_stroke(const std::string& label) = 0;

    virtual void dab(const BrushDab& dab) = 0;

    virtual void end_stroke() = 0;

    /// The cells changed since the last call (by strokes, applies, undo and
    /// redo).
    virtual std::vector<GridRect> take_dirty() = 0;

    /// A grayscale PNG's heights (throws std::runtime_error).
    virtual HeightGrid import_png(const std::string& path) = 0;

    virtual void export_png(const std::string& path) = 0;

    /// A glTF mesh's top surface as heights (throws std::runtime_error).
    virtual HeightGrid import_mesh(const std::string& path) = 0;

    virtual HeightGrid generate(GenerateSettings settings) = 0;

    /// Sets every corner height from `grid`: one undo step.
    virtual void apply(const HeightGrid& grid, const std::string& label) = 0;

    /// The map number (WLD.NNN).
    virtual int map() const = 0;

    /// The WLD file's bytes when changed since loaded or saved; null when not.
    virtual std::optional<std::vector<std::uint8_t>> edited() = 0;

    /// Writes the terrain into the folder mod when it changed since loaded or
    /// saved; the path written relative to the mod, else null.
    virtual std::optional<std::string> save(const std::string& mod_folder) = 0;

    /// Writes the terrain into a scratch mod (play-test) when changed; the
    /// saved state stays.
    virtual void write_copy(const std::string& mod_folder) = 0;
};

/// The Terrain panel's file and generator commands over the model: an import
/// or Generate... gives a pending field shown as a preview, apply puts it on
/// the terrain (one undo step), discard drops it. Failures are kept in error()
/// for the panel, not thrown.
class TerrainActions {
public:
    explicit TerrainActions(std::function<TerrainModel*()> model)
        : model_(std::move(model)) {}

    const std::optional<HeightGrid>& pending() const { return pending_; }
    const std::optional<std::string>& pending_label() const {
        return pending_label_;
    }
    const std::optional<std::string>& error() const { return error_; }

    bool import_png(const std::string& path);
    bool import_mesh(const std::string& path);
    bool generate(GenerateSettings settings);
    bool export_png(const std::string& path);

    /// The pending field onto the terrain; false when none.
    bool apply_pending();

    void discard();

private:
    /// An operation that yields a field to preview.
    bool stage(std::function<HeightGrid(TerrainModel&)> make,
               std::string label);

    bool run(const std::function<bool(TerrainModel&)>& operation);

    std::function<TerrainModel*()> model_;
    std::optional<HeightGrid> pending_;
    std::optional<std::string> pending_label_;
    std::optional<std::string> error_;
};

}  // namespace skynet::editor
