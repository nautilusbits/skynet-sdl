#include "editor/terrain_import.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/gltf.h"
#include "editor/terrain_edit.h"

namespace skynet::editor {

namespace {

constexpr double sample_max = 65535.0;

double bilinear(const GreyImage& image, double x, double y) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, image.width - 1);
    const int y1 = std::min(y0 + 1, image.height - 1);
    const double u = x - x0;
    const double v = y - y0;
    const auto sample = [&](int px, int py) {
        return static_cast<double>(
            image.samples[static_cast<std::size_t>(py) *
                              static_cast<std::size_t>(image.width) +
                          static_cast<std::size_t>(px)]);
    };
    const double top = sample(x0, y0) + (sample(x1, y0) - sample(x0, y0)) * u;
    const double bottom =
        sample(x0, y1) + (sample(x1, y1) - sample(x0, y1)) * u;
    return top + (bottom - top) * v;
}

/// `v` as a cell index near 0..`last` (no float-to-int overflow: a mesh may
/// hold any finite coordinate).
float cell_range(float v, int last) {
    return std::clamp(v, -1.0f, static_cast<float>(last) + 1.0f);
}

/// Every corner inside triangle (a, b, c) (x = column, z = row, y = height)
/// takes the larger of its height there and its own.
void rasterise(const retroeng::Vec3& a, const retroeng::Vec3& b,
               const retroeng::Vec3& c, int width, int height,
               std::vector<std::optional<double>>& heights) {
    constexpr float edge = -1e-4f;
    const float area =
        (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
    if (!std::isfinite(area) || std::fabs(area) < 1e-9f) {
        return;
    }

    const int c0 = std::max(
        static_cast<int>(std::ceil(cell_range(
            std::min(a.x, std::min(b.x, c.x)), width - 1))),
        0);
    const int c1 = std::min(
        static_cast<int>(std::floor(cell_range(
            std::max(a.x, std::max(b.x, c.x)), width - 1))),
        width - 1);
    const int r0 = std::max(
        static_cast<int>(std::ceil(cell_range(
            std::min(a.z, std::min(b.z, c.z)), height - 1))),
        0);
    const int r1 = std::min(
        static_cast<int>(std::floor(cell_range(
            std::max(a.z, std::max(b.z, c.z)), height - 1))),
        height - 1);
    for (int row = r0; row <= r1; ++row) {
        for (int col = c0; col <= c1; ++col) {
            const float wa = ((b.x - col) * (c.z - row) -
                              (c.x - col) * (b.z - row)) /
                             area;
            const float wb = ((c.x - col) * (a.z - row) -
                              (a.x - col) * (c.z - row)) /
                             area;
            const float wc = 1 - wa - wb;
            if (wa < edge || wb < edge || wc < edge) {
                continue;
            }

            const float h = wa * a.y + wb * b.y + wc * c.y;
            const std::size_t i = static_cast<std::size_t>(row * width + col);
            heights[i] = heights[i].has_value()
                             ? std::max(*heights[i], static_cast<double>(h))
                             : static_cast<double>(h);
        }
    }
}

}  // namespace

HeightRange HeightRange::full() {
    return HeightRange{0.0, TerrainEdit::max_height()};
}

std::vector<std::uint8_t> TerrainImport::export_png(
    TerrainEdit& terrain, PngDepth depth, std::optional<HeightRange> range) {
    const HeightRange r = range.value_or(HeightRange::full());
    const int width = terrain.width();
    const int height = terrain.height();
    std::vector<std::uint16_t> samples(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            const double t =
                r.span() > 0.0
                    ? (terrain.corner_height(col, row) - r.min) / r.span()
                    : 0.0;
            samples[static_cast<std::size_t>(row * width + col)] =
                static_cast<std::uint16_t>(std::nearbyint(
                    std::clamp(t, 0.0, 1.0) * sample_max));
        }
    }

    return TerrainPng::encode(width, height, samples, depth);
}

void TerrainImport::import_png(TerrainEdit& terrain,
                               const std::vector<std::uint8_t>& png,
                               std::optional<HeightRange> range) {
    const std::vector<double> values = heights(
        TerrainPng::decode(png), terrain.width(), terrain.height(),
        range.value_or(HeightRange::full()));
    std::vector<std::optional<double>> heights(values.begin(), values.end());
    terrain.set_heights(heights, "Import heightmap");
}

std::vector<double> TerrainImport::heights(const GreyImage& image, int width,
                                           int height, HeightRange range) {
    std::vector<double> values(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            // Corner centres map onto pixel centres: the field's edges onto
            // the image's edges.
            const double x =
                width > 1
                    ? col * static_cast<double>(image.width - 1) /
                          static_cast<double>(width - 1)
                    : 0.0;
            const double y =
                height > 1
                    ? row * static_cast<double>(image.height - 1) /
                          static_cast<double>(height - 1)
                    : 0.0;
            values[static_cast<std::size_t>(row * width + col)] =
                range.min + bilinear(image, x, y) / sample_max * range.span();
        }
    }
    return values;
}

int TerrainImport::import_mesh(
    TerrainEdit& terrain, const std::vector<std::uint8_t>& gltf, MeshFit fit,
    std::optional<HeightRange> range,
    std::function<std::optional<std::vector<std::uint8_t>>(const std::string&)>
        resolve) {
    const retroeng::GltfModel model = retroeng::Gltf::load(gltf, resolve);
    const std::vector<std::optional<double>> values = sample_mesh(
        model, terrain.width(), terrain.height(), fit,
        range.value_or(HeightRange::full()));
    int count = 0;
    for (const std::optional<double>& value : values) {
        if (value.has_value()) {
            ++count;
        }
    }
    terrain.set_heights(values, "Import mesh");
    return count;
}

std::vector<std::optional<double>> TerrainImport::sample_mesh(
    const retroeng::GltfModel& model, int width, int height, MeshFit fit,
    HeightRange range) {
    std::vector<std::optional<double>> heights(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    const auto [min, max] = model.bounds();
    const retroeng::Vec3 span = max - min;
    if (span.x <= 0.0f || span.z <= 0.0f) {
        return heights;
    }

    // Mesh space -> (column, row, height).
    float sx = static_cast<float>(width - 1) / span.x;
    float sz = static_cast<float>(height - 1) / span.z;
    float ox = 0.0f;
    float oz = 0.0f;
    double sy = 0.0;
    if (fit == MeshFit::Uniform) {
        sx = sz = std::min(sx, sz);
        ox = (static_cast<float>(width - 1) - span.x * sx) / 2.0f;
        oz = (static_cast<float>(height - 1) - span.z * sz) / 2.0f;
        sy = static_cast<double>(sx) * TerrainEdit::cell_size;
    } else {
        sy = span.y > 0.0f ? range.span() / static_cast<double>(span.y) : 0.0;
    }

    const auto grid = [&, min = min](const retroeng::Vec3& p) {
        return retroeng::Vec3{
            (p.x - min.x) * sx + ox,
            static_cast<float>((p.y - min.y) * sy + range.min),
            (p.z - min.z) * sz + oz};
    };

    for (const retroeng::GltfPrimitive& prim : model.primitives) {
        for (std::size_t t = 0; t + 2 < prim.indices.size(); t += 3) {
            rasterise(grid(prim.positions[prim.indices[t]]),
                      grid(prim.positions[prim.indices[t + 1]]),
                      grid(prim.positions[prim.indices[t + 2]]), width,
                      height, heights);
        }
    }

    for (std::optional<double>& value : heights) {
        if (value.has_value()) {
            value = std::clamp(*value, range.min, range.max);
        }
    }
    return heights;
}

}  // namespace skynet::editor
