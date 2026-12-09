#pragma once

// Port of SkyNet.Edit/TerrainGenerator.cs: a new map's ground: seeded fractal
// noise, a light thermal erosion, levelled areas (bases, landing pads) and
// tiles by height. Integer-hashed noise and a fixed pass order: one seed, one
// field.

#include <memory>
#include <optional>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "editor/terrain_import.h"
#include "formats/wld_terrain.h"

namespace skynet::editor {

class TerrainEdit;

/// A disc the generator levels: corners within `radius` cells of (col, row) at
/// `height` (null: their mean), blended into the land over `blend` more cells.
struct FlatArea {
    int col = 0;
    int row = 0;
    double radius = 0.0;
    std::optional<double> height;
    double blend = 8.0;
};

/// A height band's tile: corners below `below` world units take `tile` (the
/// first band that fits).
struct TileBand {
    double below = 0.0;
    int tile = 0;
};

/// The generator's settings. Heights run from `range`'s min to max;
/// `feature_cells` is the size of the largest hills in cells; erosion moves
/// material down slopes steeper than `talus` world units per cell,
/// `erosion_passes` times.
struct TerrainGenSettings {
    int seed = 1;
    int width = formats::WldTerrain::grid_w;
    int height = formats::WldTerrain::grid_h;
    HeightRange range{0.0, 2400.0};
    double feature_cells = 64.0;
    int octaves = 5;
    double persistence = 0.5;
    double lacunarity = 2.0;
    int erosion_passes = 20;
    double talus = 160.0;
    /// Share (0..1) of the excess slope a pass moves.
    double erosion_rate = 0.5;
    std::vector<FlatArea> flats;
    /// Tiles by height; empty: tiles stay.
    std::vector<TileBand> tiles;
};

/// A new map's ground from seeded fractal noise, thermal erosion, levelled
/// areas and tiles by height.
class TerrainGenerator {
public:
    /// The corner heights (row-major, width x height), world units.
    static std::vector<double> heights(const TerrainGenSettings& settings);

    /// The tiles for `heights` by `settings.tiles`; null where no band fits.
    static std::vector<std::optional<int>> tiles(
        const TerrainGenSettings& settings,
        const std::vector<double>& heights);

    /// A new terrain for MAP.`map` made from `settings` (no undo step on
    /// `history`: it is new).
    static std::unique_ptr<TerrainEdit> generate(
        int map, const TerrainGenSettings& settings,
        retroeng::editor::UndoStack* history = nullptr);

    /// Regenerates `terrain`'s heights (and tiles, with bands) as one undo
    /// step.
    static void apply(TerrainEdit& terrain,
                      const TerrainGenSettings& settings);

private:
    /// Thermal erosion: each pass, a corner steeper than the talus to its
    /// lowest neighbour sheds part of the excess to it; changes are gathered
    /// first and applied after, so the scan order does not matter.
    static void erode(std::vector<double>& heights, int width, int height,
                      const TerrainGenSettings& settings);

    static void flatten(std::vector<double>& heights, int width, int height,
                        const FlatArea& flat);
};

}  // namespace skynet::editor
