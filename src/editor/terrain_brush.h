#pragma once

// Port of SkyNet.Edit/TerrainBrush.cs: what a brush does, how its effect fades
// from the centre, a brush's settings, and the brushes over a TerrainEdit.
// Each dab is an undo step that merges into the stroke's previous dab, so one
// stroke (press, drag, end_stroke on release) is one undo step. A stroke
// sculpts a fine copy of the heights and writes each corner's nearest curve
// index, so dabs smaller than a curve step add up instead of rounding away.

#include <cstddef>
#include <utility>
#include <vector>

#include "editor/terrain_edit.h"

namespace skynet::editor {

/// What a terrain brush does.
enum class BrushTool {
    /// Lifts the ground.
    Raise,
    /// Sinks the ground.
    Lower,
    /// Pulls each corner toward its neighbours' mean.
    Smooth,
    /// Pulls each corner toward TerrainBrush::flatten_height.
    Flatten,
    /// Adds seeded noise (TerrainBrush::seed, TerrainBrush::noise_cells).
    Noise,
    /// Paints TerrainBrush::tile with TerrainBrush::turn on the cells under it.
    Paint,
};

/// How a brush's effect fades from its centre (weight 1) to its rim
/// (weight 0).
enum class BrushFalloff {
    /// Full weight to the rim.
    Constant,
    /// 1 - t.
    Linear,
    /// Smoothstep: 1 - (3t^2 - 2t^3).
    Smooth,
    /// A dome: sqrt(1 - t^2).
    Sphere,
};

/// A brush's settings. `radius` is in world units; `strength` 0..1 per dab:
/// Raise, Lower and Noise move a corner up to TerrainBrushes::step_per_dab
/// world units, Smooth and Flatten pull it that share of the way.
struct TerrainBrush {
    BrushTool tool = BrushTool::Raise;
    double radius = 4 * TerrainEdit::cell_size;
    double strength = 0.5;
    BrushFalloff falloff = BrushFalloff::Smooth;

    /// Flatten's target, world units (pick it with TerrainEdit::height_at).
    double flatten_height = 0.0;

    /// Paint's tile (0-63) and its turn.
    int tile = 0;
    TileTurn turn = TileTurn::None;

    /// Noise's seed and feature size in cells.
    int seed = 1;
    double noise_cells = 4.0;

    /// The weight at `distance` from the centre: 0 at the rim and beyond.
    double weight(double distance) const;
};

/// One corner a dab reaches.
struct BrushFootprint {
    int col = 0;
    int row = 0;
    double weight = 0.0;
};

/// The brushes over a TerrainEdit. Each dab is an undo step that merges into
/// the stroke's previous dab, so one stroke is one undo step.
class TerrainBrushes {
public:
    /// World units a Raise / Lower / Noise dab of strength 1 moves a corner at
    /// the centre.
    static constexpr double step_per_dab = 160.0;

    explicit TerrainBrushes(TerrainEdit& terrain) : terrain_(&terrain) {}

    /// True while a stroke is open.
    bool in_stroke() const { return stroke_ != nullptr; }

    /// The corners (or, for Paint, the cells) a dab at world (x, DOS z)
    /// reaches, with their weights.
    std::vector<BrushFootprint> footprint(const TerrainBrush& brush, double x,
                                          double z) const;

    /// One dab at world (x, DOS z); opens a stroke when none is open.
    void dab(const TerrainBrush& brush, double x, double z);

    /// Ends the stroke: the next dab starts a new undo step.
    void end_stroke();

private:
    /// The corner's new fine height under one dab.
    double target(const TerrainBrush& brush, std::vector<double>& fine, int col,
                  int row, double weight) const;

    double neighbours(std::vector<double>& fine, int col, int row) const;

    /// The stroke's fine height of a corner: taken from the terrain when the
    /// corner's byte no longer matches it (first touch, or changed by an undo
    /// or another edit since).
    double fine_at(std::vector<double>& fine, int col, int row) const;

    std::vector<double>& fine();

    TerrainEdit* terrain_;
    std::vector<double> fine_;
    bool stroke_token_ = false;
    const void* stroke_ = nullptr;
};

}  // namespace skynet::editor
