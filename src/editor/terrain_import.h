#pragma once

// Port of SkyNet.Edit/TerrainImport.cs: terrain in and out: greyscale heightmap
// PNGs (8 or 16-bit, one pixel per corner, row 0 north; another size is
// resampled bilinearly) and a glTF mesh sampled from above (each corner takes
// the highest surface over it, as a ray cast down would hit it). Imports are
// one undo step each.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/terrain_png.h"

namespace retroeng {
struct GltfModel;
}

namespace skynet::editor {

class TerrainEdit;

/// The heights a heightmap's black (min) and white (max) stand for, world
/// units.
struct HeightRange {
    double min = 0.0;
    double max = 0.0;

    /// The whole height curve: 0 to TerrainEdit::max_height().
    static HeightRange full();

    double span() const { return max - min; }
};

/// How a mesh is laid over the terrain.
enum class MeshFit {
    /// One scale for x, z and height: the mesh's larger side fits the field,
    /// centred; heights from HeightRange::min up.
    Uniform,
    /// x and z each fill the field; the mesh's height span fills the
    /// HeightRange.
    Stretch,
};

/// Terrain import and export.
class TerrainImport {
public:
    /// The terrain's heights as a greyscale PNG, `range` (default
    /// HeightRange::full()) from black to white.
    static std::vector<std::uint8_t> export_png(
        TerrainEdit& terrain, PngDepth depth,
        std::optional<HeightRange> range = std::nullopt);

    /// Sets the heights from a heightmap PNG, black to white over `range`
    /// (default HeightRange::full()). Throws std::runtime_error when the PNG
    /// does not read.
    static void import_png(TerrainEdit& terrain,
                           const std::vector<std::uint8_t>& png,
                           std::optional<HeightRange> range = std::nullopt);

    /// The heights of `image` resampled (bilinear) to `width` x `height`
    /// corners.
    static std::vector<double> heights(const GreyImage& image, int width,
                                       int height, HeightRange range);

    /// Sets the heights from a glTF (.glb or .gltf; `resolve` gives files
    /// beside it); corners the mesh does not cover keep theirs. Returns the
    /// corners set; throws std::runtime_error when the file does not read.
    static int import_mesh(
        TerrainEdit& terrain, const std::vector<std::uint8_t>& gltf,
        MeshFit fit = MeshFit::Uniform,
        std::optional<HeightRange> range = std::nullopt,
        std::function<std::optional<std::vector<std::uint8_t>>(
            const std::string&)> resolve = {});

    /// The heights a mesh gives `width` x `height` corners: the mesh's x runs
    /// east (columns), its z south (rows), y up (glTF's axes as the game draws
    /// them); each corner takes the highest triangle over it, null where none
    /// is.
    static std::vector<std::optional<double>> sample_mesh(
        const retroeng::GltfModel& model, int width, int height, MeshFit fit,
        HeightRange range);
};

}  // namespace skynet::editor
