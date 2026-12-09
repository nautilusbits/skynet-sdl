#include "editor/terrain_brush.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "editor/terrain_noise.h"

namespace skynet::editor {

namespace {

const char* tool_name(BrushTool tool) {
    switch (tool) {
        case BrushTool::Raise: return "Raise";
        case BrushTool::Lower: return "Lower";
        case BrushTool::Smooth: return "Smooth";
        case BrushTool::Flatten: return "Flatten";
        case BrushTool::Noise: return "Noise";
        case BrushTool::Paint: return "Paint";
    }
    return "Raise";
}

}  // namespace

double TerrainBrush::weight(double distance) const {
    if (radius <= 0.0 || distance >= radius) {
        return 0.0;
    }
    const double t = distance / radius;
    switch (falloff) {
        case BrushFalloff::Constant: return 1.0;
        case BrushFalloff::Linear: return 1.0 - t;
        case BrushFalloff::Sphere: return std::sqrt(1.0 - t * t);
        default: return 1.0 - t * t * (3.0 - 2.0 * t);
    }
}

std::vector<BrushFootprint> TerrainBrushes::footprint(
    const TerrainBrush& brush, double x, double z) const {
    std::vector<BrushFootprint> result;

    // Paint weighs cell centres, the sculpt tools corners.
    const double centre = brush.tool == BrushTool::Paint ? 0.5 : 0.0;
    const double fc = x / TerrainEdit::cell_size - centre;
    const double fr =
        terrain_->height() - z / TerrainEdit::cell_size - centre;
    const double reach = brush.radius / TerrainEdit::cell_size;
    const int c0 =
        std::max(static_cast<int>(std::floor(fc - reach)), 0);
    const int c1 = std::min(static_cast<int>(std::ceil(fc + reach)),
                            terrain_->width() - 1);
    const int r0 =
        std::max(static_cast<int>(std::floor(fr - reach)), 0);
    const int r1 = std::min(static_cast<int>(std::ceil(fr + reach)),
                            terrain_->height() - 1);
    for (int row = r0; row <= r1; ++row) {
        for (int col = c0; col <= c1; ++col) {
            const double dx = col - fc;
            const double dy = row - fr;
            const double d =
                std::sqrt(dx * dx + dy * dy) * TerrainEdit::cell_size;
            const double w = brush.weight(d);
            if (w > 0.0) {
                result.push_back(BrushFootprint{col, row, w});
            }
        }
    }
    return result;
}

void TerrainBrushes::dab(const TerrainBrush& brush, double x, double z) {
    if (stroke_ == nullptr) {
        stroke_ = &stroke_token_;
    }
    const std::vector<BrushFootprint> points = footprint(brush, x, z);
    TerrainDiff diff(terrain_->width());
    if (brush.tool == BrushTool::Paint) {
        const std::uint8_t paint =
            TerrainEdit::tile_byte(brush.tile, brush.turn);
        for (const BrushFootprint& point : points) {
            diff.add(formats::WldLayer::Tile, point.col, point.row,
                     terrain_->raw(formats::WldLayer::Tile, point.col,
                                   point.row),
                     paint);
        }

        terrain_->execute(std::move(diff),
                          "Paint tile " + std::to_string(brush.tile), stroke_);
        return;
    }

    std::vector<double>& fine = this->fine();
    struct Target {
        int col;
        int row;
        double value;
    };
    std::vector<Target> targets;
    targets.reserve(points.size());
    for (const BrushFootprint& point : points) {
        targets.push_back(Target{point.col, point.row,
                                 target(brush, fine, point.col, point.row,
                                        point.weight)});
    }
    for (const Target& entry : targets) {
        const std::size_t index = static_cast<std::size_t>(
            entry.row * terrain_->width() + entry.col);
        fine[index] = std::clamp(entry.value, 0.0, TerrainEdit::max_height());
        diff.add(formats::WldLayer::Height, entry.col, entry.row,
                 terrain_->raw(formats::WldLayer::Height, entry.col,
                               entry.row),
                 terrain_->height_byte(entry.col, entry.row, fine[index]));
    }

    terrain_->execute(std::move(diff), tool_name(brush.tool), stroke_);
}

void TerrainBrushes::end_stroke() {
    stroke_ = nullptr;
    fine_.clear();
    terrain_->history().end_merge();
}

double TerrainBrushes::target(const TerrainBrush& brush,
                              std::vector<double>& fine, int col, int row,
                              double weight) const {
    const double h = fine_at(fine, col, row);
    const double s = std::clamp(brush.strength, 0.0, 1.0) * weight;
    switch (brush.tool) {
        case BrushTool::Raise: return h + step_per_dab * s;
        case BrushTool::Lower: return h - step_per_dab * s;
        case BrushTool::Flatten: return h + (brush.flatten_height - h) * s;
        case BrushTool::Smooth:
            return h + (neighbours(fine, col, row) - h) * s;
        case BrushTool::Noise:
            return h + step_per_dab * s *
                           TerrainNoise::value(
                               brush.seed, col / brush.noise_cells,
                               row / brush.noise_cells);
        default: return h;
    }
}

double TerrainBrushes::neighbours(std::vector<double>& fine, int col,
                                  int row) const {
    double sum = 0.0;
    int count = 0;
    const int offsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& offset : offsets) {
        const int c = col + offset[0];
        const int r = row + offset[1];
        if (c < 0 || r < 0 || c >= terrain_->width() ||
            r >= terrain_->height()) {
            continue;
        }
        sum += fine_at(fine, c, r);
        ++count;
    }
    return count > 0 ? sum / count : fine_at(fine, col, row);
}

double TerrainBrushes::fine_at(std::vector<double>& fine, int col,
                               int row) const {
    const std::size_t index =
        static_cast<std::size_t>(row * terrain_->width() + col);
    const int curve_index = terrain_->height_index(col, row);
    if (std::isnan(fine[index]) ||
        TerrainEdit::index_for(fine[index], curve_index) != curve_index) {
        fine[index] = terrain_->corner_height(col, row);
    }
    return fine[index];
}

std::vector<double>& TerrainBrushes::fine() {
    const std::size_t size = static_cast<std::size_t>(
        terrain_->width() * terrain_->height());
    if (fine_.empty() || fine_.size() != size) {
        fine_.assign(size, std::numeric_limits<double>::quiet_NaN());
    }
    return fine_;
}

}  // namespace skynet::editor
