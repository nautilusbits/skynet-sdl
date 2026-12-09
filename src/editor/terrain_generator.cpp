#include "editor/terrain_generator.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "editor/terrain_edit.h"
#include "editor/terrain_noise.h"
#include "formats/bytes.h"

namespace skynet::editor {

std::vector<double> TerrainGenerator::heights(
    const TerrainGenSettings& settings) {
    const int width = settings.width;
    const int height = settings.height;
    std::vector<double> values(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            const double n = TerrainNoise::fractal(
                settings.seed, col / settings.feature_cells,
                row / settings.feature_cells, settings.octaves,
                settings.persistence, settings.lacunarity);
            values[static_cast<std::size_t>(row * width + col)] =
                settings.range.min + (n + 1) / 2 * settings.range.span();
        }
    }

    erode(values, width, height, settings);
    for (const FlatArea& flat : settings.flats) {
        flatten(values, width, height, flat);
    }

    for (double& value : values) {
        value = std::clamp(value, settings.range.min, settings.range.max);
    }

    return values;
}

std::vector<std::optional<int>> TerrainGenerator::tiles(
    const TerrainGenSettings& settings, const std::vector<double>& heights) {
    std::vector<std::optional<int>> result(heights.size());
    for (std::size_t i = 0; i < result.size(); ++i) {
        for (const TileBand& band : settings.tiles) {
            if (heights[i] < band.below) {
                result[i] = band.tile;
                break;
            }
        }
    }
    return result;
}

std::unique_ptr<TerrainEdit> TerrainGenerator::generate(
    int map, const TerrainGenSettings& settings,
    retroeng::editor::UndoStack* history) {
    formats::WldFile file = formats::WldFile::create(settings.width,
                                                     settings.height);
    // C#'s WldFile is a shared mutable object, so the preview edits `file`.
    // Here the preview edits a copy; its bytes become the returned file.
    TerrainEdit preview(map, file.clone());
    apply(preview, settings);
    const std::vector<std::uint8_t> bytes = preview.to_bytes();
    std::optional<formats::WldFile> edited =
        formats::WldFile::read(formats::ByteSpan(bytes));
    if (!edited.has_value()) {
        throw std::runtime_error("generated terrain does not read back");
    }
    return std::make_unique<TerrainEdit>(map, std::move(*edited), history);
}

void TerrainGenerator::apply(TerrainEdit& terrain,
                             const TerrainGenSettings& settings) {
    TerrainGenSettings sized = settings;
    sized.width = terrain.width();
    sized.height = terrain.height();
    const std::vector<double> values = heights(sized);
    std::vector<std::optional<double>> height_options(values.begin(),
                                                     values.end());
    std::optional<std::vector<std::optional<int>>> tile_options;
    if (!sized.tiles.empty()) {
        tile_options = tiles(sized, values);
    }
    terrain.apply(&height_options,
                  tile_options.has_value() ? &*tile_options : nullptr,
                  "Generate terrain (seed " + std::to_string(sized.seed) +
                      ")");
}

void TerrainGenerator::erode(std::vector<double>& heights, int width,
                             int height,
                             const TerrainGenSettings& settings) {
    std::vector<double> delta(heights.size());
    const int offsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int pass = 0; pass < settings.erosion_passes; ++pass) {
        std::fill(delta.begin(), delta.end(), 0.0);
        for (int row = 0; row < height; ++row) {
            for (int col = 0; col < width; ++col) {
                const std::size_t i =
                    static_cast<std::size_t>(row * width + col);
                int lowest = -1;
                double drop = settings.talus;
                for (const auto& offset : offsets) {
                    const int c = col + offset[0];
                    const int r = row + offset[1];
                    if (c < 0 || r < 0 || c >= width || r >= height) {
                        continue;
                    }
                    const std::size_t neighbour =
                        static_cast<std::size_t>(r * width + c);
                    const double d = heights[i] - heights[neighbour];
                    if (d > drop) {
                        lowest = static_cast<int>(neighbour);
                        drop = d;
                    }
                }

                if (lowest < 0) {
                    continue;
                }

                const double moved =
                    (drop - settings.talus) / 2 * settings.erosion_rate;
                delta[i] -= moved;
                delta[static_cast<std::size_t>(lowest)] += moved;
            }
        }

        for (std::size_t i = 0; i < heights.size(); ++i) {
            heights[i] += delta[i];
        }
    }
}

void TerrainGenerator::flatten(std::vector<double>& heights, int width,
                               int height, const FlatArea& flat) {
    const double reach = flat.radius + std::max(flat.blend, 0.0);
    const int c0 =
        std::max(static_cast<int>(std::floor(flat.col - reach)), 0);
    const int c1 = std::min(static_cast<int>(std::ceil(flat.col + reach)),
                            width - 1);
    const int r0 = std::max(static_cast<int>(std::floor(flat.row - reach)), 0);
    const int r1 = std::min(static_cast<int>(std::ceil(flat.row + reach)),
                            height - 1);
    const auto distance = [&](int col, int row) {
        const double dc = col - flat.col;
        const double dr = row - flat.row;
        return std::sqrt(dc * dc + dr * dr);
    };

    // The level: given, or the mean inside the disc.
    std::optional<double> level = flat.height;
    if (!level.has_value()) {
        double sum = 0.0;
        int count = 0;
        for (int row = r0; row <= r1; ++row) {
            for (int col = c0; col <= c1; ++col) {
                if (distance(col, row) <= flat.radius) {
                    sum += heights[static_cast<std::size_t>(row * width + col)];
                    ++count;
                }
            }
        }

        level = count > 0
                    ? sum / count
                    : heights[static_cast<std::size_t>(
                                  std::clamp(flat.row, 0, height - 1) * width +
                                  std::clamp(flat.col, 0, width - 1))];
    }

    for (int row = r0; row <= r1; ++row) {
        for (int col = c0; col <= c1; ++col) {
            const double d = distance(col, row);
            if (d > reach) {
                continue;
            }

            // 1 inside the disc, a smoothstep down to 0 across the blend
            // ring.
            const double t =
                d <= flat.radius || flat.blend <= 0.0
                    ? 1.0
                    : 1.0 - (d - flat.radius) / flat.blend;
            const double k = t * t * (3.0 - 2.0 * t);
            const std::size_t i =
                static_cast<std::size_t>(row * width + col);
            heights[i] += (*level - heights[i]) * k;
        }
    }
}

}  // namespace skynet::editor
