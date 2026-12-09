#include "formats/wld_terrain.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace skynet::formats {
namespace {

constexpr std::array<std::int16_t, 128> k_height_curve = {
    0,    40,   40,   40,   80,   80,   80,   120,  120,  120,
    160,  160,  160,  200,  200,  200,  240,  240,  240,  280,
    280,  320,  320,  320,  360,  360,  400,  400,  400,  440,
    440,  480,  480,  480,  520,  520,  560,  560,  600,  600,
    600,  640,  640,  680,  680,  720,  720,  760,  760,  800,
    800,  840,  840,  880,  880,  920,  920,  960,  1000, 1000,
    1040, 1040, 1080, 1120, 1120, 1160, 1160, 1200, 1240, 1240,
    1280, 1320, 1320, 1360, 1400, 1440, 1440, 1480, 1520, 1560,
    1600, 1600, 1640, 1680, 1720, 1760, 1800, 1840, 1880, 1920,
    1960, 2000, 2040, 2080, 2120, 2200, 2240, 2280, 2320, 2400,
    2440, 2520, 2560, 2640, 2680, 2760, 2840, 2920, 3000, 3080,
    3160, 3240, 3360, 3440, 3560, 3680, 3800, 3960, 4080, 4280,
    4440, 4680, 4920, 5200, 5560, 6040, 6680, 7760,
};

constexpr std::array<std::uint8_t, 16> k_material_blend = {
    0x00, 0x04, 0x13, 0x1D, 0x08, 0x01, 0x09, 0x1C,
    0x17, 0x0D, 0x02, 0x0E, 0x21, 0x1C, 0x12, 0x03,
};

constexpr std::array<std::uint8_t, 64> k_material_remap = {
    0x00, 0x01, 0x02, 0x03, 0x00, 0xFF, 0xFF, 0xFF,
    0x01, 0x01, 0xFF, 0xFF, 0xFF, 0x02, 0x02, 0xFF,
    0xFF, 0xFF, 0x03, 0x00, 0xFF, 0xFF, 0xFF, 0x02,
    0x01, 0xFF, 0xFF, 0xFF, 0x03, 0x00, 0xFF, 0xFF,
    0xFF, 0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

constexpr std::array<std::uint8_t, 256> k_coalesce_tile = {
    0xFF, 0xC5, 0xD4, 0xDE, 0x45, 0x70, 0xFE, 0xFE, 0x54, 0xFE, 0x16, 0xFE, 0x5E, 0xFE, 0xFE, 0x72,
    0x05, 0xC6, 0x22, 0x24, 0x06, 0x07, 0x0B, 0x26, 0x62, 0x0B, 0xFE, 0xFE, 0x24, 0x1A, 0xFE, 0xFE,
    0x14, 0x28, 0xD5, 0x29, 0x22, 0xFE, 0x28, 0xFE, 0x55, 0x0B, 0x16, 0x10, 0x29, 0xFE, 0x10, 0xFE,
    0x1E, 0xE4, 0xE3, 0xDF, 0x24, 0xFE, 0xFE, 0x1B, 0x23, 0xFE, 0xFE, 0xEC, 0x1F, 0x1A, 0x10, 0x20,
    0x85, 0x86, 0xD5, 0xA4, 0x46, 0x87, 0x22, 0x66, 0x15, 0x22, 0xFE, 0xFE, 0x64, 0xA6, 0xFE, 0xFE,
    0x30, 0xC7, 0xFE, 0xFE, 0x47, 0xFF, 0xCA, 0xD9, 0xFE, 0x4A, 0x73, 0xFE, 0xFE, 0x59, 0xFE, 0x74,
    0xFE, 0x25, 0x15, 0xFE, 0x22, 0x0A, 0xCB, 0x67, 0x15, 0x0B, 0x0C, 0x2A, 0xFE, 0xA7, 0x6A, 0xFE,
    0xFE, 0x26, 0xFE, 0xEB, 0x24, 0x19, 0x67, 0xDA, 0xFE, 0x27, 0xFE, 0x6D, 0x2B, 0x1A, 0x2D, 0x1B,
    0x94, 0xE2, 0xD5, 0xE3, 0x22, 0xFE, 0x55, 0xFE, 0x95, 0x28, 0x96, 0x23, 0x1F, 0xFE, 0x23, 0xFE,
    0xFE, 0xE5, 0x25, 0xFE, 0x46, 0x8A, 0x8B, 0x27, 0x22, 0x4B, 0x8C, 0x6A, 0xFE, 0x67, 0xAA, 0xFE,
    0x31, 0xFE, 0xD6, 0xFE, 0xFE, 0x33, 0xCC, 0xFE, 0x56, 0x4C, 0xFF, 0xCF, 0xFE, 0xFE, 0x4F, 0x75,
    0xFE, 0xFE, 0x29, 0xEC, 0xFE, 0xFE, 0x2A, 0xED, 0x69, 0x6A, 0x0F, 0xD0, 0x2C, 0x2D, 0x10, 0x11,
    0x9E, 0x24, 0x23, 0x9F, 0x64, 0xFE, 0xFE, 0xAB, 0x63, 0xFE, 0xFE, 0xAC, 0x5F, 0x6B, 0x6C, 0xA0,
    0xFE, 0xE6, 0xFE, 0x2B, 0x26, 0x99, 0x27, 0x9A, 0xFE, 0xE7, 0xFE, 0xAD, 0x6B, 0x5A, 0x6D, 0x9B,
    0xFE, 0xFE, 0xE9, 0x2C, 0xFE, 0xFE, 0xEA, 0x2D, 0x29, 0x2A, 0x8F, 0x90, 0x6C, 0x6D, 0x50, 0x91,
    0x32, 0xFE, 0xFE, 0xE0, 0xFE, 0x34, 0xFE, 0xDB, 0xFE, 0xFE, 0x35, 0xD1, 0x60, 0x5B, 0x51, 0xFF,
};

constexpr std::array<std::uint8_t, 3> k_water_materials = {58, 59, 61};

}  // namespace

const std::array<std::int16_t, 128>& WldTerrain::height_curve() {
    return k_height_curve;
}
const std::array<std::uint8_t, 16>& WldTerrain::material_blend() {
    return k_material_blend;
}
const std::array<std::uint8_t, 64>& WldTerrain::material_remap() {
    return k_material_remap;
}
const std::array<std::uint8_t, 256>& WldTerrain::coalesce_tile() {
    return k_coalesce_tile;
}
const std::array<std::uint8_t, 3>& WldTerrain::water_materials() {
    return k_water_materials;
}

std::optional<WldTerrain> WldTerrain::parse(ByteSpan bytes, bool smooth) {
    if (bytes.size < static_cast<std::size_t>(chunk_table_offset) + 16) {
        return std::nullopt;
    }

    const std::int64_t chunks_x = read_u32(bytes, 4);
    const std::int64_t chunks_y = read_u32(bytes, 8);
    if (chunks_x <= 0 || chunks_y <= 0 || chunks_x > 4 || chunks_y > 4) {
        return std::nullopt;
    }
    if (chunks_x * chunk_cells != grid_w || chunks_y * chunk_cells != grid_h) {
        return std::nullopt;
    }

    const int width_chunks = static_cast<int>(chunks_x);
    const int height_chunks = static_cast<int>(chunks_y);
    constexpr int chunk_layer = chunk_cells * chunk_cells;

    std::vector<std::int64_t> data_offset(
        static_cast<std::size_t>(width_chunks) * height_chunks);
    std::vector<int> present(data_offset.size());
    int missing = 0;
    for (int cy = 0; cy < height_chunks; ++cy) {
        for (int cx = 0; cx < width_chunks; ++cx) {
            const std::size_t ci =
                static_cast<std::size_t>(cy) * static_cast<std::size_t>(width_chunks) +
                static_cast<std::size_t>(cx);
            const std::size_t table_offset =
                static_cast<std::size_t>(chunk_table_offset) + ci * 4;
            if (table_offset + 4 > bytes.size) {
                return std::nullopt;
            }
            const std::int64_t offset =
                read_u32(bytes, table_offset) + chunk_header_size;
            int count = 0;
            for (int layer = 0; layer < 4; ++layer) {
                if (offset + static_cast<std::int64_t>(layer + 1) * chunk_layer >
                    static_cast<std::int64_t>(bytes.size)) {
                    break;
                }
                ++count;
            }
            missing += 4 - count;
            data_offset[ci] = offset;
            present[ci] = count;
        }
    }

    std::array<std::vector<std::uint8_t>, 4> layers;
    for (int layer = 0; layer < 4; ++layer) {
        std::vector<std::uint8_t> data(layer_bytes, 0);
        for (int cy = 0; cy < height_chunks; ++cy) {
            for (int row = 0; row < chunk_cells; ++row) {
                for (int cx = 0; cx < width_chunks; ++cx) {
                    const std::size_t ci =
                        static_cast<std::size_t>(cy) *
                            static_cast<std::size_t>(width_chunks) +
                        static_cast<std::size_t>(cx);
                    if (layer >= present[ci]) {
                        continue;  // stays zero
                    }
                    const std::size_t src = static_cast<std::size_t>(
                        data_offset[ci] +
                        static_cast<std::int64_t>(layer) * chunk_layer +
                        row * chunk_cells);
                    const std::size_t dst =
                        static_cast<std::size_t>(cy * chunk_cells + row) *
                            grid_w +
                        static_cast<std::size_t>(cx) * chunk_cells;
                    std::memcpy(data.data() + dst, bytes.data + src,
                                chunk_cells);
                }
            }
        }
        layers[static_cast<std::size_t>(layer)] = std::move(data);
    }

    if (smooth) {
        WldTerrain::smooth_materials(layers[2]);
    }
    return WldTerrain(std::move(layers), missing);
}

void WldTerrain::smooth_materials(std::vector<std::uint8_t>& layer2) {
    // Pass 1: a cell whose four orthogonal neighbours hold one same raw byte
    // nb becomes BLEND[(nb & 3) * 4 + (centre & 3)].
    for (int row = 1; row < grid_h - 1; ++row) {
        for (int col = 1; col < grid_w - 1; ++col) {
            const std::size_t index = static_cast<std::size_t>(row) * grid_w +
                                      static_cast<std::size_t>(col);
            const int centre = layer2[index];
            if (k_material_remap[static_cast<std::size_t>(centre & 0x3F)] == 0xFF) {
                continue;
            }
            const int west = layer2[index - 1];
            const int east = layer2[index + 1];
            const int north = layer2[index - grid_w];
            const int south = layer2[index + grid_w];
            if (west == east && west == north && west == south) {
                layer2[index] = k_material_blend[static_cast<std::size_t>(
                    ((west & 3) << 2) | (centre & 3))];
            }
        }
    }

    // Pass 2: 2x2 corner coalesce.
    for (int row = 0; row < grid_h - 1; ++row) {
        int col = 0;
        while (col < grid_w - 1) {
            const std::size_t index = static_cast<std::size_t>(row) * grid_w +
                                      static_cast<std::size_t>(col);
            const int tl = layer2[index];
            const int tr = layer2[index + 1];
            const int bl = layer2[index + grid_w];
            const int br = layer2[index + grid_w + 1];
            const int r_tl =
                k_material_remap[static_cast<std::size_t>(tl & 0x3F)];
            const int r_tr =
                k_material_remap[static_cast<std::size_t>(tr & 0x3F)];
            const int r_bl =
                k_material_remap[static_cast<std::size_t>(bl & 0x3F)];
            const int r_br =
                k_material_remap[static_cast<std::size_t>(br & 0x3F)];
            if (r_tl != 0xFF && r_tr != 0xFF && r_bl != 0xFF &&
                r_br != 0xFF) {
                const int pattern =
                    ((r_tl & 3) << 4) | ((r_bl & 3) << 2) | (r_tr & 3) |
                    ((r_br & 3) << 6);
                const int out =
                    k_coalesce_tile[static_cast<std::size_t>(pattern)];
                if (out == 0xFE) {
                    // Copy TR onto BR and redo this cell. Then rBR == rTR, and
                    // no such pattern maps to 0xFE again, so this cannot loop.
                    layer2[index + grid_w + 1] =
                        static_cast<std::uint8_t>(tr);
                    continue;
                }
                if (out != 0xFF) {
                    layer2[index] = static_cast<std::uint8_t>(out);
                }
            }
            ++col;
        }
    }
}

int WldTerrain::sample_byte(int layer, int col, int row) const {
    if (layer < 0 || layer > 3 || col < 0 || col >= grid_w || row < 0 ||
        row >= grid_h) {
        return 0;
    }
    return layers_[static_cast<std::size_t>(layer)]
                  [static_cast<std::size_t>(row) * grid_w +
                   static_cast<std::size_t>(col)];
}

double WldTerrain::corner_height(int col, int row) const {
    return k_height_curve[static_cast<std::size_t>(
        sample_byte(0, col, row) & 0x7F)];
}

std::pair<int, int> WldTerrain::cell_for_world(double wx, double wz) {
    const int col = static_cast<int>(wx / world_per_cell) & 0xFF;
    const int row = static_cast<int>((z_flip_k - wz) / world_per_cell) & 0xFF;
    return {col, row};
}

double WldTerrain::height_at(double wx, double wz) const {
    const auto [c, r] = cell_for_world(wx, wz);
    const double fx = wx / world_per_cell;
    const double fz = (z_flip_k - wz) / world_per_cell;
    const double u = fx - std::floor(fx);
    const double v = fz - std::floor(fz);
    const int c1 = std::min(c + 1, grid_w - 1);
    const int r1 = std::min(r + 1, grid_h - 1);
    const double h_nw = corner_height(c, r);
    const double h_ne = corner_height(c1, r);
    const double h_sw = corner_height(c, r1);
    const double h_se = corner_height(c1, r1);
    if (u >= v) {
        return h_nw + u * (h_ne - h_nw) + v * (h_se - h_ne);
    }
    return h_nw + v * (h_sw - h_nw) + u * (h_se - h_sw);
}

bool WldTerrain::is_water_at(double wx, double wz) const {
    const auto [c, r] = cell_for_world(wx, wz);
    const auto tile = static_cast<std::uint8_t>(sample_byte(2, c, r) & 0x3F);
    return std::find(k_water_materials.begin(), k_water_materials.end(),
                     tile) != k_water_materials.end();
}

std::vector<float> WldTerrain::height_grid() const {
    const std::vector<std::uint8_t>& layer0 =
        layers_[static_cast<std::size_t>(WldLayer::Height)];
    std::vector<float> grid(layer_bytes);
    for (std::size_t i = 0; i < grid.size(); ++i) {
        grid[i] = static_cast<float>(
            k_height_curve[static_cast<std::size_t>(layer0[i] & 0x7F)]);
    }
    return grid;
}

}  // namespace skynet::formats
