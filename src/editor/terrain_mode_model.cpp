#include "editor/terrain_mode_model.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/gltf.h"
#include "editor/terrain_edit.h"
#include "editor/terrain_generator.h"
#include "editor/terrain_import.h"
#include "editor/terrain_png.h"
#include "assets/mods/map_terrains.h"

namespace skynet::editor {

namespace {

constexpr int tile_bits = 0x3F;
constexpr int turn_bits = 0xC0;

std::vector<std::uint8_t> read_bytes(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + path);
    }

    std::vector<std::uint8_t> bytes;
    char buffer[8192];
    while (in) {
        in.read(buffer, static_cast<std::streamsize>(sizeof(buffer)));
        const std::streamsize count = in.gcount();
        bytes.insert(bytes.end(), buffer, buffer + count);
    }
    return bytes;
}

void write_bytes(const std::string& path,
                 const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }

    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
}

}  // namespace

int TerrainModeModel::corners() const {
    return terrain_->width();
}

float TerrainModeModel::height(int col, int row) const {
    return static_cast<float>(terrain_->corner_height(col, row));
}

int TerrainModeModel::tile(int col, int row) {
    // Layer 2 as the game draws it (smoothed when loaded), else as stored.
    const formats::WldTerrain* wld = terrain_->to_wld();
    return wld != nullptr
               ? wld->sample_byte(static_cast<int>(formats::WldLayer::Tile),
                                  col, row)
               : terrain_->raw(formats::WldLayer::Tile, col, row);
}

const formats::WldTerrain* TerrainModeModel::ground() {
    return terrain_->to_wld();
}

int TerrainModeModel::map() const {
    return terrain_->map();
}

void TerrainModeModel::begin_stroke(const std::string&) {}

void TerrainModeModel::dab(const BrushDab& dab) {
    // Turn: the cell under the centre a quarter on (its own undo step).
    if (dab.tool == TerrainTool::Turn) {
        const std::pair<int, int> cell =
            terrain_->cell_at(dab.centre.x, -dab.centre.y);
        terrain_->turn_tile(cell.first, cell.second);
        return;
    }

    BrushTool tool = BrushTool::Raise;
    switch (dab.tool) {
        case TerrainTool::Lower: tool = BrushTool::Lower; break;
        case TerrainTool::Smooth: tool = BrushTool::Smooth; break;
        case TerrainTool::Flatten: tool = BrushTool::Flatten; break;
        case TerrainTool::Noise: tool = BrushTool::Noise; break;
        case TerrainTool::Paint: tool = BrushTool::Paint; break;
        default: tool = BrushTool::Raise; break;
    }

    // Raise / Lower / Noise amounts are world units; a dab of strength 1 moves
    // step_per_dab.
    const double strength =
        tool == BrushTool::Raise || tool == BrushTool::Lower ||
                tool == BrushTool::Noise
            ? dab.amount / TerrainBrushes::step_per_dab
            : static_cast<double>(dab.amount);
    TerrainBrush brush;
    brush.tool = tool;
    brush.radius = dab.radius;
    brush.strength = std::clamp(strength, 0.0, 1.0);
    brush.falloff = dab.falloff;
    brush.flatten_height = dab.target;
    brush.tile = dab.tile & tile_bits;
    brush.turn = static_cast<TileTurn>(dab.tile & turn_bits);
    brush.seed = dab.seed;
    terrain_->brushes().dab(brush, dab.centre.x, -dab.centre.y);
}

void TerrainModeModel::end_stroke() {
    terrain_->brushes().end_stroke();
}

std::vector<GridRect> TerrainModeModel::take_dirty() {
    const GridRect rect = terrain_->take_dirty();
    return rect.is_empty() ? std::vector<GridRect>{}
                           : std::vector<GridRect>{rect};
}

HeightGrid TerrainModeModel::import_png(const std::string& path) {
    const GreyImage image = TerrainPng::decode(read_bytes(path));
    return grid(TerrainImport::heights(image, terrain_->width(),
                                       terrain_->height(),
                                       HeightRange::full()));
}

void TerrainModeModel::export_png(const std::string& path) {
    write_bytes(path,
                TerrainImport::export_png(*terrain_, PngDepth::Bits16));
}

HeightGrid TerrainModeModel::import_mesh(const std::string& path) {
    const std::filesystem::path dir =
        std::filesystem::path(std::filesystem::absolute(path)).parent_path();
    const auto beside =
        [dir](const std::string& name)
        -> std::optional<std::vector<std::uint8_t>> {
        const std::filesystem::path file = dir / name;
        std::error_code error;
        if (!std::filesystem::exists(file, error)) {
            return std::nullopt;
        }
        return read_bytes(file.string());
    };
    const retroeng::GltfModel model =
        retroeng::Gltf::load(read_bytes(path), beside);
    return grid(TerrainImport::sample_mesh(model, terrain_->width(),
                                           terrain_->height(),
                                           MeshFit::Uniform,
                                           HeightRange::full()));
}

HeightGrid TerrainModeModel::generate(GenerateSettings settings) {
    TerrainGenSettings generator;
    generator.seed = settings.seed;
    generator.width = terrain_->width();
    generator.height = terrain_->height();
    generator.range =
        HeightRange{settings.min_height, settings.max_height};
    // Roughness: smaller hills and rougher octaves.
    generator.feature_cells =
        static_cast<double>(96.0f - 64.0f * settings.roughness);
    generator.persistence = 0.3 + 0.4 * settings.roughness;
    return grid(TerrainGenerator::heights(generator));
}

void TerrainModeModel::apply(const HeightGrid& grid,
                             const std::string& label) {
    std::vector<std::optional<double>> heights(grid.heights.size());
    for (std::size_t i = 0; i < heights.size(); ++i) {
        heights[i] = static_cast<double>(grid.heights[i]);
    }

    terrain_->set_heights(heights, label);
}

std::optional<std::string> TerrainModeModel::save(
    const std::string& mod_folder) {
    if (!terrain_->is_changed()) {
        return std::nullopt;
    }

    terrain_->save(mod_folder);
    return mods::MapTerrains::path_of(terrain_->map());
}

void TerrainModeModel::write_copy(const std::string& mod_folder) {
    if (terrain_->is_changed()) {
        terrain_->write_copy(mod_folder);
    }
}

std::optional<std::vector<std::uint8_t>> TerrainModeModel::edited() {
    if (!terrain_->is_changed()) {
        return std::nullopt;
    }

    return terrain_->to_bytes();
}

HeightGrid TerrainModeModel::grid(const std::vector<double>& values) {
    HeightGrid result;
    result.size = terrain_->width();
    result.heights.resize(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        result.heights[i] = static_cast<float>(values[i]);
    }
    return result;
}

HeightGrid TerrainModeModel::grid(
    const std::vector<std::optional<double>>& values) {
    HeightGrid result;
    result.size = terrain_->width();
    result.heights.resize(values.size());
    const int width = terrain_->width();
    for (std::size_t i = 0; i < values.size(); ++i) {
        const int col = static_cast<int>(i) % width;
        const int row = static_cast<int>(i) / width;
        result.heights[i] = static_cast<float>(
            values[i].value_or(terrain_->corner_height(col, row)));
    }
    return result;
}

}  // namespace skynet::editor
